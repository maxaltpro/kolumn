/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "inputparser.h"

#include "formula/evaluator.h"
#include "numberformat.h"

#include <QDate>
#include <QDateTime>
#include <QTime>

namespace InputParser
{

static int decimalsIn(const QString &text, const QLocale &locale)
{
    const qsizetype pos = text.lastIndexOf(locale.decimalPoint());
    if (pos < 0) {
        return 0;
    }
    int n = 0;
    for (qsizetype i = pos + 1; i < text.size() && text[i].isDigit(); ++i) {
        ++n;
    }
    return n;
}

static bool parseNumber(const QString &text, const QLocale &locale, double &out)
{
    bool ok = false;
    out = locale.toDouble(text, &ok);
    if (ok) {
        return true;
    }
    out = QLocale::c().toDouble(text, &ok);
    if (ok) {
        return true;
    }
    // Accept grouped numbers in the C locale only when the locale uses "," grouping.
    if (locale.groupSeparator() == u",") {
        QString stripped = text;
        stripped.remove(u',');
        out = QLocale::c().toDouble(stripped, &ok);
    }
    return ok;
}

static bool parseDate(const QString &text, const QLocale &locale, QDate &date, QString &format)
{
    struct Candidate {
        QString qtFormat;
        QString code;
    };
    const QString shortFmt = locale.dateFormat(QLocale::ShortFormat);
    QString shortFmt4 = shortFmt;
    if (!shortFmt4.contains(QLatin1String("yyyy"))) {
        shortFmt4.replace(QLatin1String("yy"), QLatin1String("yyyy"));
    }
    const QList<Candidate> candidates = {
        {QStringLiteral("yyyy-MM-dd"), QStringLiteral("yyyy-mm-dd")},
        {QStringLiteral("yyyy-M-d"), QStringLiteral("yyyy-mm-dd")},
        {shortFmt4, NumberFormat::shortDateCode(locale)},
        {shortFmt, NumberFormat::shortDateCode(locale)},
        {locale.dateFormat(QLocale::LongFormat), NumberFormat::longDateCode(locale)},
        {QStringLiteral("d MMM yyyy"), QStringLiteral("d mmm yyyy")},
        {QStringLiteral("d-MMM-yyyy"), QStringLiteral("d-mmm-yyyy")},
        {QStringLiteral("d-MMM-yy"), QStringLiteral("d-mmm-yy")},
        {QStringLiteral("MMM d, yyyy"), QStringLiteral("mmm d, yyyy")},
    };
    for (const Candidate &c : candidates) {
        QDate d = locale.toDate(text, c.qtFormat);
        if (!d.isValid()) {
            d = QDate::fromString(text, c.qtFormat);
        }
        if (d.isValid()) {
            // Two-digit years: Microsoft Excel maps 00–29 to 2000–2029, 30–99 to 1930–1999.
            if (!c.qtFormat.contains(QLatin1String("yyyy")) && d.year() < 1930) {
                d = d.addYears(100);
            }
            date = d;
            format = c.code;
            return true;
        }
    }
    return false;
}

static bool parseTime(const QString &text, const QLocale &locale, QTime &time, QString &format)
{
    const struct {
        const char *qt;
        const char *code;
    } candidates[] = {
        {"H:mm", "h:mm"},
        {"H:mm:ss", "h:mm:ss"},
        {"h:mm AP", "h:mm AM/PM"},
        {"h:mm:ss AP", "h:mm:ss AM/PM"},
        {"h:mmAP", "h:mm AM/PM"},
        {"h AP", "h AM/PM"},
    };
    for (const auto &c : candidates) {
        QTime t = locale.toTime(text, QString::fromLatin1(c.qt));
        if (!t.isValid()) {
            t = QTime::fromString(text, QString::fromLatin1(c.qt));
        }
        if (t.isValid()) {
            time = t;
            format = QString::fromLatin1(c.code);
            return true;
        }
    }
    return false;
}

Result parse(const QString &input, const QLocale &locale, bool date1904)
{
    Result result;
    if (input.isEmpty()) {
        return result;
    }
    if (input.startsWith(u'\'')) {
        result.value = Value::text(input.mid(1));
        return result;
    }
    if (input.size() > 1 && input.startsWith(u'=')) {
        result.formula = input.mid(1);
        return result;
    }

    const QString text = input.trimmed();
    if (text.compare(QLatin1String("TRUE"), Qt::CaseInsensitive) == 0) {
        result.value = Value::boolean(true);
        return result;
    }
    if (text.compare(QLatin1String("FALSE"), Qt::CaseInsensitive) == 0) {
        result.value = Value::boolean(false);
        return result;
    }
    const Value::Error error = Value::errorFromString(text);
    if (error != Value::Error::None) {
        result.value = Value::error(error);
        return result;
    }

    double number = 0;
    if (parseNumber(text, locale, number)) {
        result.value = Value::number(number);
        if (text.contains(locale.groupSeparator()) && locale.groupSeparator() != locale.decimalPoint()) {
            result.suggestedFormat = NumberFormat::numberCode(decimalsIn(text, locale), true);
        }
        return result;
    }

    // Percentages: "15%", "12,5 %"
    if (text.endsWith(u'%')) {
        const QString body = text.chopped(1).trimmed();
        if (parseNumber(body, locale, number)) {
            result.value = Value::number(number / 100.0);
            result.suggestedFormat = NumberFormat::percentCode(decimalsIn(body, locale) > 0 ? 2 : 0);
            return result;
        }
    }

    // Currency: "$1,234.50", "1.234,50 €"
    const QString symbol = locale.currencySymbol();
    if (!symbol.isEmpty() && text.contains(symbol)) {
        QString body = text;
        body.remove(symbol);
        body = body.trimmed();
        bool negative = false;
        if (body.startsWith(u'-')) {
            negative = true;
            body = body.mid(1).trimmed();
        }
        if (parseNumber(body, locale, number)) {
            result.value = Value::number(negative ? -number : number);
            result.suggestedFormat = NumberFormat::currencyCode(locale, decimalsIn(body, locale) > 0 ? 2 : 0);
            return result;
        }
    }

    // Date and time: "2024-01-31 14:30"
    {
        const qsizetype space = text.indexOf(u' ');
        if (space > 0) {
            QDate d;
            QTime t;
            QString dateCode;
            QString timeCode;
            if (parseDate(text.left(space), locale, d, dateCode) && parseTime(text.mid(space + 1).trimmed(), locale, t, timeCode)) {
                result.value = Value::number(Formula::dateToSerial(d, date1904) + t.msecsSinceStartOfDay() / 86400000.0);
                result.suggestedFormat = dateCode + u' ' + timeCode;
                return result;
            }
        }
    }
    {
        QDate d;
        QString code;
        if (parseDate(text, locale, d, code)) {
            result.value = Value::number(Formula::dateToSerial(d, date1904));
            result.suggestedFormat = code;
            return result;
        }
    }
    {
        QTime t;
        QString code;
        if (parseTime(text, locale, t, code)) {
            result.value = Value::number(t.msecsSinceStartOfDay() / 86400000.0);
            result.suggestedFormat = code;
            return result;
        }
    }

    result.value = Value::text(input);
    return result;
}

} // namespace InputParser
