/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "numberformat.h"

#include "formula/evaluator.h"

#include <QDate>
#include <QList>
#include <QRegularExpression>

#include <cmath>
#include <optional>

namespace NumberFormat
{
namespace
{

struct Token {
    enum class Kind {
        Literal,
        Zero,
        Hash,
        Question,
        Decimal,
        Thousands,
        Percent,
        Exponent,
        Fraction,
        At,
        General,
        Year,
        Month,
        Day,
        Hour,
        Minute,
        Second,
        SubSecond,
        AmPm,
        ElapsedHours,
        ElapsedMinutes,
        ElapsedSeconds,
    };
    Kind kind;
    QString text; ///< Literal text, exponent sign, or AM/PM spelling
    int count = 1; ///< run length for date/time codes
};

struct Condition {
    QString op;
    double value = 0;
    bool matches(double v) const
    {
        if (op == u"<") {
            return v < value;
        }
        if (op == u"<=") {
            return v <= value;
        }
        if (op == u">") {
            return v > value;
        }
        if (op == u">=") {
            return v >= value;
        }
        if (op == u"=") {
            return v == value;
        }
        if (op == u"<>") {
            return v != value;
        }
        return false;
    }
};

struct Section {
    QList<Token> tokens;
    QColor color;
    std::optional<Condition> condition;
    bool isDate = false;
    bool hasAmPm = false;
    bool hasText = false;
};

QColor namedColor(const QString &name)
{
    static const struct {
        const char *name;
        QRgb rgb;
    } colors[] = {
        {"black", 0x000000},
        {"blue", 0x0000ff},
        {"cyan", 0x00ffff},
        {"green", 0x00ff00},
        {"magenta", 0xff00ff},
        {"red", 0xff0000},
        {"white", 0xffffff},
        {"yellow", 0xffff00},
    };
    const QString lower = name.toLower();
    for (const auto &c : colors) {
        if (lower == QLatin1String(c.name)) {
            return QColor::fromRgb(c.rgb);
        }
    }
    return QColor();
}

bool isDateKind(Token::Kind k)
{
    switch (k) {
    case Token::Kind::Year:
    case Token::Kind::Month:
    case Token::Kind::Day:
    case Token::Kind::Hour:
    case Token::Kind::Minute:
    case Token::Kind::Second:
    case Token::Kind::SubSecond:
    case Token::Kind::AmPm:
    case Token::Kind::ElapsedHours:
    case Token::Kind::ElapsedMinutes:
    case Token::Kind::ElapsedSeconds:
        return true;
    default:
        return false;
    }
}

bool isDigitKind(Token::Kind k)
{
    return k == Token::Kind::Zero || k == Token::Kind::Hash || k == Token::Kind::Question;
}

QStringList splitSections(const QString &code)
{
    QStringList sections;
    QString current;
    bool inQuotes = false;
    bool inBracket = false;
    for (qsizetype i = 0; i < code.size(); ++i) {
        const QChar ch = code[i];
        if (ch == u'\\' && !inQuotes && i + 1 < code.size()) {
            current += ch;
            current += code[++i];
            continue;
        }
        if (ch == u'"') {
            inQuotes = !inQuotes;
        } else if (!inQuotes && ch == u'[') {
            inBracket = true;
        } else if (!inQuotes && ch == u']') {
            inBracket = false;
        } else if (!inQuotes && !inBracket && ch == u';') {
            sections.append(current);
            current.clear();
            continue;
        }
        current += ch;
    }
    sections.append(current);
    return sections;
}

void appendLiteral(QList<Token> &tokens, const QString &text)
{
    if (!tokens.isEmpty() && tokens.last().kind == Token::Kind::Literal) {
        tokens.last().text += text;
    } else {
        tokens.append({Token::Kind::Literal, text});
    }
}

Section parseSection(const QString &s)
{
    Section section;
    QList<Token> &tokens = section.tokens;
    const qsizetype n = s.size();
    bool seenDecimal = false;
    for (qsizetype i = 0; i < n; ++i) {
        const QChar ch = s[i];
        const QChar lower = ch.toLower();
        auto runLength = [&](QChar c) {
            qsizetype j = i;
            while (j < n && s[j].toLower() == c) {
                ++j;
            }
            const int len = int(j - i);
            i = j - 1;
            return len;
        };

        if (ch == u'"') {
            const qsizetype end = s.indexOf(u'"', i + 1);
            appendLiteral(tokens, s.mid(i + 1, (end < 0 ? n : end) - i - 1));
            i = end < 0 ? n : end;
        } else if (ch == u'\\' && i + 1 < n) {
            appendLiteral(tokens, QString(s[++i]));
        } else if (ch == u'_' && i + 1 < n) {
            ++i;
            appendLiteral(tokens, QStringLiteral(" "));
        } else if (ch == u'*' && i + 1 < n) {
            ++i; // fill character: not supported in fixed-width rendering
        } else if (ch == u'[') {
            const qsizetype end = s.indexOf(u']', i + 1);
            const QString inner = s.mid(i + 1, (end < 0 ? n : end) - i - 1);
            i = end < 0 ? n : end;
            const QString li = inner.toLower();
            if (namedColor(inner).isValid()) {
                section.color = namedColor(inner);
            } else if (li.startsWith(QLatin1String("color"))) {
                // [ColorN] — the 56-colour legacy palette; approximate with black.
                section.color = QColor(Qt::black);
            } else if (li == u"h" || li == u"hh") {
                tokens.append({Token::Kind::ElapsedHours, QString(), int(li.size())});
            } else if (li == u"m" || li == u"mm") {
                tokens.append({Token::Kind::ElapsedMinutes, QString(), int(li.size())});
            } else if (li == u"s" || li == u"ss") {
                tokens.append({Token::Kind::ElapsedSeconds, QString(), int(li.size())});
            } else if (inner.startsWith(u'$')) {
                const qsizetype dash = inner.indexOf(u'-');
                appendLiteral(tokens, inner.mid(1, dash < 0 ? -1 : dash - 1));
            } else if (!inner.isEmpty() && QStringView(u"<>=").contains(inner.front())) {
                Condition c;
                qsizetype k = 0;
                while (k < inner.size() && QStringView(u"<>=").contains(inner[k])) {
                    ++k;
                }
                c.op = inner.left(k);
                c.value = inner.mid(k).toDouble();
                section.condition = c;
            }
        } else if (ch == u'0') {
            tokens.append({Token::Kind::Zero});
        } else if (ch == u'#') {
            tokens.append({Token::Kind::Hash});
        } else if (ch == u'?') {
            tokens.append({Token::Kind::Question});
        } else if (ch == u'.') {
            // In time formats ".00" are fractions of a second.
            if (!tokens.isEmpty() && (tokens.last().kind == Token::Kind::Second || tokens.last().kind == Token::Kind::ElapsedSeconds) && i + 1 < n
                && s[i + 1] == u'0') {
                ++i;
                const int len = runLength(u'0');
                tokens.append({Token::Kind::SubSecond, QString(), len});
            } else if (!seenDecimal) {
                tokens.append({Token::Kind::Decimal});
                seenDecimal = true;
            } else {
                appendLiteral(tokens, QStringLiteral("."));
            }
        } else if (ch == u',') {
            tokens.append({Token::Kind::Thousands});
        } else if (ch == u'%') {
            tokens.append({Token::Kind::Percent});
        } else if ((ch == u'E' || ch == u'e') && i + 1 < n && (s[i + 1] == u'+' || s[i + 1] == u'-')) {
            tokens.append({Token::Kind::Exponent, QString(s[i + 1])});
            ++i;
        } else if (ch == u'/') {
            tokens.append({Token::Kind::Fraction, QStringLiteral("/")});
        } else if (ch == u'@') {
            tokens.append({Token::Kind::At});
            section.hasText = true;
        } else if (s.mid(i, 7).compare(QLatin1String("General"), Qt::CaseInsensitive) == 0) {
            tokens.append({Token::Kind::General});
            i += 6;
        } else if (s.mid(i, 5).compare(QLatin1String("AM/PM"), Qt::CaseInsensitive) == 0) {
            tokens.append({Token::Kind::AmPm, QStringLiteral("AM/PM")});
            section.hasAmPm = true;
            i += 4;
        } else if (s.mid(i, 3).compare(QLatin1String("A/P"), Qt::CaseInsensitive) == 0) {
            tokens.append({Token::Kind::AmPm, s.mid(i, 3)});
            section.hasAmPm = true;
            i += 2;
        } else if (lower == u'y') {
            tokens.append({Token::Kind::Year, QString(), runLength(u'y')});
        } else if (lower == u'm') {
            tokens.append({Token::Kind::Month, QString(), runLength(u'm')});
        } else if (lower == u'd') {
            tokens.append({Token::Kind::Day, QString(), runLength(u'd')});
        } else if (lower == u'h') {
            tokens.append({Token::Kind::Hour, QString(), runLength(u'h')});
        } else if (lower == u's') {
            tokens.append({Token::Kind::Second, QString(), runLength(u's')});
        } else {
            appendLiteral(tokens, QString(ch));
        }
    }

    // Resolve "m": minutes when after an hour or before a second.
    for (qsizetype i = 0; i < tokens.size(); ++i) {
        if (tokens[i].kind != Token::Kind::Month || tokens[i].count > 2) {
            continue;
        }
        Token::Kind prev = Token::Kind::Literal;
        for (qsizetype j = i - 1; j >= 0; --j) {
            if (isDateKind(tokens[j].kind)) {
                prev = tokens[j].kind;
                break;
            }
        }
        Token::Kind next = Token::Kind::Literal;
        for (qsizetype j = i + 1; j < tokens.size(); ++j) {
            if (isDateKind(tokens[j].kind)) {
                next = tokens[j].kind;
                break;
            }
        }
        if (prev == Token::Kind::Hour || prev == Token::Kind::ElapsedHours || next == Token::Kind::Second || next == Token::Kind::ElapsedSeconds) {
            tokens[i].kind = Token::Kind::Minute;
        }
    }
    for (const Token &t : std::as_const(tokens)) {
        if (isDateKind(t.kind)) {
            section.isDate = true;
            break;
        }
    }
    return section;
}

QString generalNumber(double v, const QLocale &locale)
{
    QString s = Value::numberToString(v);
    // Microsoft Excel's General format shows at most ~11 significant characters in a default-width cell.
    const double a = std::fabs(v);
    if (a != 0.0 && (a >= 1e11 || a < 1e-9)) {
        s = QString::number(v, 'E', 5);
        // trim mantissa zeros: 1.50000E+12 → 1.5E+12
        const qsizetype e = s.indexOf(u'E');
        QString mantissa = s.left(e);
        while (mantissa.endsWith(u'0')) {
            mantissa.chop(1);
        }
        if (mantissa.endsWith(u'.')) {
            mantissa.chop(1);
        }
        QString exp = s.mid(e + 1);
        const QChar sign = exp.front();
        exp.remove(0, 1);
        while (exp.size() > 2 && exp.front() == u'0') {
            exp.remove(0, 1);
        }
        s = mantissa + u'E' + sign + exp;
    } else if (s.size() > 11 && s.contains(u'.')) {
        const qsizetype intLen = s.indexOf(u'.');
        const int decimals = std::max(0, int(10 - intLen));
        s = QString::number(v, 'f', decimals);
        if (s.contains(u'.')) {
            while (s.endsWith(u'0')) {
                s.chop(1);
            }
            if (s.endsWith(u'.')) {
                s.chop(1);
            }
        }
    }
    s.replace(u'.', locale.decimalPoint());
    return s;
}

QString groupDigits(const QString &digits, const QLocale &locale)
{
    const QString sep = locale.groupSeparator();
    QString out;
    const qsizetype n = digits.size();
    for (qsizetype i = 0; i < n; ++i) {
        out += digits[i];
        const qsizetype remaining = n - i - 1;
        if (remaining > 0 && remaining % 3 == 0) {
            out += sep;
        }
    }
    return out;
}

/// Best rational approximation with a denominator of at most @p maxDenominator.
void approximateFraction(double x, int maxDenominator, long long &num, long long &den)
{
    long long bestNum = 0;
    long long bestDen = 1;
    double bestErr = x;
    for (long long d = 1; d <= maxDenominator; ++d) {
        const long long n = std::llround(x * d);
        const double e = std::fabs(x - double(n) / d);
        if (e < bestErr - 1e-12) {
            bestErr = e;
            bestNum = n;
            bestDen = d;
        }
    }
    num = bestNum;
    den = bestDen;
}

QString formatNumberSection(double value, const Section &section, bool showSign, const QLocale &locale)
{
    const QList<Token> &tokens = section.tokens;
    for (const Token &t : tokens) {
        if (t.kind == Token::Kind::General) {
            QString out;
            for (const Token &u : tokens) {
                out += u.kind == Token::Kind::General ? generalNumber(showSign ? value : std::fabs(value), locale)
                                                      : (u.kind == Token::Kind::Literal ? u.text : QString());
            }
            return out;
        }
    }

    // Locate structural positions.
    qsizetype decimalPos = -1;
    qsizetype exponentPos = -1;
    qsizetype fractionPos = -1;
    int percentCount = 0;
    for (qsizetype i = 0; i < tokens.size(); ++i) {
        switch (tokens[i].kind) {
        case Token::Kind::Decimal:
            if (decimalPos < 0 && exponentPos < 0) {
                decimalPos = i;
            }
            break;
        case Token::Kind::Exponent:
            if (exponentPos < 0) {
                exponentPos = i;
            }
            break;
        case Token::Kind::Fraction:
            if (fractionPos < 0) {
                fractionPos = i;
            }
            break;
        case Token::Kind::Percent:
            ++percentCount;
            break;
        default:
            break;
        }
    }
    const qsizetype numberEnd = exponentPos >= 0 ? exponentPos : tokens.size();
    const qsizetype intEnd = decimalPos >= 0 ? decimalPos : numberEnd;

    // Fraction formats: "# ?/?", "?/??"
    bool fractionMode = false;
    if (fractionPos > 0 && decimalPos < 0 && exponentPos < 0) {
        bool before = false;
        bool after = false;
        for (qsizetype i = 0; i < fractionPos; ++i) {
            before |= isDigitKind(tokens[i].kind);
        }
        for (qsizetype i = fractionPos + 1; i < tokens.size(); ++i) {
            after |= isDigitKind(tokens[i].kind);
        }
        fractionMode = before && after;
    }

    double v = std::fabs(value) * std::pow(100.0, percentCount);

    int intPlaceholders = 0;
    int intZeros = 0;
    bool grouping = false;
    int scaleCommas = 0;
    {
        qsizetype firstDigit = -1;
        qsizetype lastDigit = -1;
        for (qsizetype i = 0; i < intEnd; ++i) {
            if (isDigitKind(tokens[i].kind)) {
                if (firstDigit < 0) {
                    firstDigit = i;
                }
                lastDigit = i;
            }
        }
        for (qsizetype i = 0; i < intEnd; ++i) {
            if (tokens[i].kind == Token::Kind::Thousands) {
                if (i > firstDigit && i < lastDigit) {
                    grouping = true;
                } else if (i > lastDigit && lastDigit >= 0) {
                    ++scaleCommas;
                }
            }
        }
    }
    for (int i = 0; i < scaleCommas; ++i) {
        v /= 1000.0;
    }

    if (fractionMode) {
        // Whole part placeholders are the digit tokens before the numerator's
        // first placeholder, separated by a literal.
        qsizetype numStart = fractionPos - 1;
        while (numStart > 0 && isDigitKind(tokens[numStart - 1].kind)) {
            --numStart;
        }
        bool hasWhole = false;
        for (qsizetype i = 0; i < numStart; ++i) {
            hasWhole |= isDigitKind(tokens[i].kind);
        }
        int denDigits = 0;
        QString fixedDen;
        for (qsizetype i = fractionPos + 1; i < tokens.size(); ++i) {
            if (isDigitKind(tokens[i].kind)) {
                ++denDigits;
            } else if (tokens[i].kind == Token::Kind::Literal && tokens[i].text.front().isDigit()) {
                fixedDen += tokens[i].text;
            }
        }
        long long whole = hasWhole ? (long long)std::floor(v) : 0;
        const double frac = v - whole;
        long long num = 0;
        long long den = 1;
        if (!fixedDen.isEmpty()) {
            den = fixedDen.toLongLong();
            num = std::llround(frac * den);
        } else {
            approximateFraction(frac, int(std::pow(10, std::max(1, denDigits))) - 1, num, den);
        }
        if (num == den && hasWhole) {
            ++whole;
            num = 0;
        }
        QString out;
        if (showSign && value < 0) {
            out += u'-';
        }
        if (hasWhole && whole != 0) {
            out += QString::number(whole);
        }
        if (num != 0) {
            if (hasWhole && whole != 0) {
                out += u' ';
            }
            out += QString::number(num) + u'/' + QString::number(den);
        } else if (!hasWhole || whole == 0) {
            out += u'0';
        }
        return out;
    }

    int fracPlaceholders = 0;
    for (qsizetype i = decimalPos + 1; decimalPos >= 0 && i < numberEnd; ++i) {
        if (isDigitKind(tokens[i].kind)) {
            ++fracPlaceholders;
        }
    }
    for (qsizetype i = 0; i < intEnd; ++i) {
        if (isDigitKind(tokens[i].kind)) {
            ++intPlaceholders;
            if (tokens[i].kind == Token::Kind::Zero) {
                ++intZeros;
            }
        }
    }

    int exponent = 0;
    if (exponentPos >= 0 && v != 0.0) {
        const int intDigits = std::max(1, intPlaceholders);
        exponent = int(std::floor(std::log10(v))) - (intDigits - 1);
        // Engineering-style formats ("##0.0E+0") use exponents divisible by the placeholder count.
        if (intPlaceholders > 1) {
            exponent = int(std::floor(std::log10(v) / intPlaceholders)) * intPlaceholders;
        }
        v /= std::pow(10.0, exponent);
        const double rounded = std::round(v * std::pow(10.0, fracPlaceholders)) / std::pow(10.0, fracPlaceholders);
        if (intPlaceholders <= 1 && rounded >= 10.0) {
            v /= 10.0;
            ++exponent;
        }
    }

    // Round and split into digit strings.
    QString fixed = QString::number(v, 'f', fracPlaceholders);
    QString intDigits = fixed.section(u'.', 0, 0);
    QString fracDigits = fracPlaceholders > 0 ? fixed.section(u'.', 1, 1) : QString();
    if (intDigits == u"0" && intZeros == 0) {
        intDigits.clear();
    }
    const bool isZeroResult = (intDigits.isEmpty() || intDigits.toLongLong() == 0) && !fracDigits.contains(QRegularExpression(QStringLiteral("[1-9]")));

    // Fraction digits: trim optional trailing placeholders.
    QStringList fracOut;
    {
        QList<Token::Kind> fracKinds;
        for (qsizetype i = decimalPos + 1; decimalPos >= 0 && i < numberEnd; ++i) {
            if (isDigitKind(tokens[i].kind)) {
                fracKinds.append(tokens[i].kind);
            }
        }
        for (int i = 0; i < fracDigits.size(); ++i) {
            fracOut.append(QString(fracDigits[i]));
        }
        for (qsizetype i = fracKinds.size() - 1; i >= 0; --i) {
            if (fracOut[i] != u"0") {
                break;
            }
            if (fracKinds[i] == Token::Kind::Hash) {
                fracOut[i].clear();
            } else if (fracKinds[i] == Token::Kind::Question) {
                fracOut[i] = QStringLiteral(" ");
            } else {
                break;
            }
        }
    }

    // Integer digits: distribute right to left over the placeholders.
    QStringList intOut(intPlaceholders);
    {
        QList<Token::Kind> intKinds;
        for (qsizetype i = 0; i < intEnd; ++i) {
            if (isDigitKind(tokens[i].kind)) {
                intKinds.append(tokens[i].kind);
            }
        }
        if (grouping) {
            QString padded = intDigits;
            while (padded.size() < intZeros) {
                padded.prepend(u'0');
            }
            if (!intOut.isEmpty()) {
                intOut[0] = groupDigits(padded, locale);
            }
        } else {
            qsizetype d = intDigits.size() - 1;
            for (qsizetype p = intKinds.size() - 1; p >= 0; --p) {
                if (d >= 0) {
                    intOut[p] = intDigits[d--];
                } else if (intKinds[p] == Token::Kind::Zero) {
                    intOut[p] = QStringLiteral("0");
                } else if (intKinds[p] == Token::Kind::Question) {
                    intOut[p] = QStringLiteral(" ");
                }
            }
            if (d >= 0 && !intOut.isEmpty()) {
                intOut[0].prepend(intDigits.left(d + 1));
            }
        }
    }

    QString out;
    int intIndex = 0;
    int fracIndex = 0;
    bool inExponent = false;
    QString expDigits;
    int expPlaceholders = 0;
    for (qsizetype i = exponentPos + 1; exponentPos >= 0 && i < tokens.size(); ++i) {
        if (isDigitKind(tokens[i].kind)) {
            ++expPlaceholders;
        }
    }
    expDigits = QString::number(std::abs(exponent));
    while (expDigits.size() < expPlaceholders) {
        expDigits.prepend(u'0');
    }
    bool expWritten = false;

    for (qsizetype i = 0; i < tokens.size(); ++i) {
        const Token &t = tokens[i];
        switch (t.kind) {
        case Token::Kind::Literal:
            out += t.text;
            break;
        case Token::Kind::Zero:
        case Token::Kind::Hash:
        case Token::Kind::Question:
            if (inExponent) {
                if (!expWritten) {
                    out += expDigits;
                    expWritten = true;
                }
            } else if (i < intEnd) {
                out += intOut.value(intIndex++);
            } else {
                out += fracOut.value(fracIndex++);
            }
            break;
        case Token::Kind::Decimal:
            out += locale.decimalPoint();
            break;
        case Token::Kind::Thousands:
            break;
        case Token::Kind::Percent:
            out += u'%';
            break;
        case Token::Kind::Exponent:
            out += u'E';
            if (exponent < 0) {
                out += u'-';
            } else if (t.text == u"+") {
                out += u'+';
            }
            inExponent = true;
            break;
        case Token::Kind::Fraction:
            out += u'/';
            break;
        case Token::Kind::At:
            break;
        default:
            break;
        }
    }
    if (showSign && value < 0 && !isZeroResult) {
        out.prepend(u'-');
    }
    return out;
}

QString formatDateSection(double serial, const Section &section, const QLocale &locale, bool date1904)
{
    if (serial < 0) {
        return QStringLiteral("########");
    }
    bool hasSubSecond = false;
    int subSecondDigits = 0;
    for (const Token &t : section.tokens) {
        if (t.kind == Token::Kind::SubSecond) {
            hasSubSecond = true;
            subSecondDigits = t.count;
        }
    }
    // Round to the displayed precision.
    const double unitsPerDay = 86400.0 * std::pow(10.0, hasSubSecond ? subSecondDigits : 0);
    const double rounded = std::round(serial * unitsPerDay) / unitsPerDay;
    long long dayNumber = (long long)std::floor(rounded);
    const double dayFraction = rounded - dayNumber;
    const long long totalUnits = std::llround(dayFraction * unitsPerDay);
    const double unitsPerSecond = unitsPerDay / 86400.0;
    const long long secondsOfDay = (long long)(totalUnits / unitsPerSecond);
    const long long subUnits = totalUnits - (long long)(secondsOfDay * unitsPerSecond);

    int year;
    int month;
    int day;
    int dayOfWeek; // 1 = Monday
    if (!date1904 && dayNumber == 60) {
        year = 1900;
        month = 2;
        day = 29;
        dayOfWeek = 3;
    } else if (!date1904 && dayNumber == 0) {
        // Microsoft Excel shows serial 0 as "1900-01-00".
        year = 1900;
        month = 1;
        day = 0;
        dayOfWeek = 6;
    } else {
        const QDate d = Formula::serialToDate(double(dayNumber), date1904);
        year = d.year();
        month = d.month();
        day = d.day();
        dayOfWeek = d.dayOfWeek();
    }
    const int hour = int(secondsOfDay / 3600);
    const int minute = int((secondsOfDay / 60) % 60);
    const int second = int(secondsOfDay % 60);

    auto pad = [](long long n, int width) {
        return QStringLiteral("%1").arg(n, width, 10, QLatin1Char('0'));
    };

    QString out;
    for (const Token &t : section.tokens) {
        switch (t.kind) {
        case Token::Kind::Literal:
            out += t.text;
            break;
        case Token::Kind::Year:
            out += t.count <= 2 ? pad(year % 100, 2) : pad(year, 4);
            break;
        case Token::Kind::Month:
            if (t.count == 1) {
                out += QString::number(month);
            } else if (t.count == 2) {
                out += pad(month, 2);
            } else if (t.count == 3) {
                out += locale.monthName(month, QLocale::ShortFormat);
            } else if (t.count == 5) {
                out += locale.monthName(month, QLocale::LongFormat).left(1);
            } else {
                out += locale.monthName(month, QLocale::LongFormat);
            }
            break;
        case Token::Kind::Day:
            if (t.count == 1) {
                out += QString::number(day);
            } else if (t.count == 2) {
                out += pad(day, 2);
            } else if (t.count == 3) {
                out += locale.dayName(dayOfWeek, QLocale::ShortFormat);
            } else {
                out += locale.dayName(dayOfWeek, QLocale::LongFormat);
            }
            break;
        case Token::Kind::Hour: {
            int h = hour;
            if (section.hasAmPm) {
                h = hour % 12;
                if (h == 0) {
                    h = 12;
                }
            }
            out += t.count >= 2 ? pad(h, 2) : QString::number(h);
            break;
        }
        case Token::Kind::Minute:
            out += t.count >= 2 ? pad(minute, 2) : QString::number(minute);
            break;
        case Token::Kind::Second:
            out += t.count >= 2 ? pad(second, 2) : QString::number(second);
            break;
        case Token::Kind::SubSecond:
            out += locale.decimalPoint() + pad(subUnits, t.count);
            break;
        case Token::Kind::AmPm: {
            const bool pm = hour >= 12;
            if (t.text.size() == 3) { // A/P
                out += pm ? t.text.right(1) : t.text.left(1);
            } else {
                QString text = pm ? locale.pmText() : locale.amText();
                if (text.isEmpty()) {
                    text = pm ? QStringLiteral("PM") : QStringLiteral("AM");
                }
                out += text;
            }
            break;
        }
        case Token::Kind::Fraction:
            out += u'/';
            break;
        // In date formats "." and "," are plain separators ("dd.mm.yyyy").
        case Token::Kind::Decimal:
            out += u'.';
            break;
        case Token::Kind::Thousands:
            out += u',';
            break;
        case Token::Kind::Percent:
            out += u'%';
            break;
        case Token::Kind::ElapsedHours:
            out += pad(dayNumber * 24 + hour, t.count);
            break;
        case Token::Kind::ElapsedMinutes:
            out += pad((dayNumber * 24 + hour) * 60 + minute, t.count);
            break;
        case Token::Kind::ElapsedSeconds:
            out += pad(((dayNumber * 24 + hour) * 60 + minute) * 60 + second, t.count);
            break;
        default:
            break;
        }
    }
    return out;
}

QString formatTextSection(const QString &text, const Section &section)
{
    QString out;
    for (const Token &t : section.tokens) {
        if (t.kind == Token::Kind::At) {
            out += text;
        } else if (t.kind == Token::Kind::Literal) {
            out += t.text;
        }
    }
    return out;
}

} // namespace

Result format(const Value &value, const QString &code, const QLocale &locale, bool date1904)
{
    Result result;
    const QString effective = code.isEmpty() ? QStringLiteral("General") : code;

    switch (value.type()) {
    case Value::Type::Empty:
        return result;
    case Value::Type::Boolean:
    case Value::Type::Error:
        result.text = value.toText();
        return result;
    case Value::Type::Text: {
        const QStringList parts = splitSections(effective);
        if (parts.size() >= 4) {
            const Section s = parseSection(parts[3]);
            result.text = formatTextSection(value.asText(), s);
            result.color = s.color;
            return result;
        }
        if (parts.size() == 1) {
            const Section s = parseSection(parts[0]);
            if (s.hasText) {
                result.text = formatTextSection(value.asText(), s);
                result.color = s.color;
                return result;
            }
        }
        result.text = value.asText();
        return result;
    }
    case Value::Type::Number:
        break;
    }

    const double v = value.asNumber();
    if (effective.compare(QLatin1String("General"), Qt::CaseInsensitive) == 0) {
        result.text = generalNumber(v, locale);
        return result;
    }

    const QStringList parts = splitSections(effective);
    QList<Section> sections;
    for (const QString &p : parts) {
        sections.append(parseSection(p));
    }

    // Choose the section.
    int index = 0;
    bool showSign = true;
    const bool hasConditions = sections.first().condition.has_value() || (sections.size() > 1 && sections[1].condition.has_value());
    if (hasConditions) {
        index = -1;
        for (int i = 0; i < std::min<int>(2, int(sections.size())); ++i) {
            if (sections[i].condition && sections[i].condition->matches(v)) {
                index = i;
                break;
            }
        }
        if (index < 0) {
            index = sections.size() > 2 ? 2 : int(sections.size()) - 1;
        }
        showSign = !sections[index].condition.has_value() || index == 0;
    } else if (sections.size() >= 3 && v == 0.0) {
        index = 2;
        showSign = false;
    } else if (sections.size() >= 2 && v < 0.0) {
        index = 1;
        showSign = false;
    }
    if (sections[index].hasText && !sections[index].isDate) {
        // A pure text section applied to a number shows the number unformatted.
        bool onlyText = true;
        for (const Token &t : sections[index].tokens) {
            onlyText &= t.kind == Token::Kind::At || t.kind == Token::Kind::Literal;
        }
        if (onlyText) {
            result.text = generalNumber(v, locale);
            return result;
        }
    }

    const Section &section = sections[index];
    result.color = section.color;
    if (section.isDate) {
        result.text = formatDateSection(showSign ? v : std::fabs(v), section, locale, date1904);
    } else {
        result.text = formatNumberSection(v, section, showSign, locale);
    }
    return result;
}

bool isDateTime(const QString &code)
{
    if (code.isEmpty() || code.compare(QLatin1String("General"), Qt::CaseInsensitive) == 0) {
        return false;
    }
    return parseSection(splitSections(code).first()).isDate;
}

Category category(const QString &code)
{
    if (code.isEmpty() || code.compare(QLatin1String("General"), Qt::CaseInsensitive) == 0) {
        return Category::General;
    }
    if (code == u"@") {
        return Category::Text;
    }
    const Section s = parseSection(splitSections(code).first());
    if (s.isDate) {
        bool hasDate = false;
        for (const Token &t : s.tokens) {
            hasDate |= t.kind == Token::Kind::Year || t.kind == Token::Kind::Month || t.kind == Token::Kind::Day;
        }
        return hasDate ? Category::Date : Category::Time;
    }
    bool percent = false;
    bool exponent = false;
    bool fraction = false;
    for (const Token &t : s.tokens) {
        percent |= t.kind == Token::Kind::Percent;
        exponent |= t.kind == Token::Kind::Exponent;
        fraction |= t.kind == Token::Kind::Fraction;
    }
    if (percent) {
        return Category::Percentage;
    }
    if (exponent) {
        return Category::Scientific;
    }
    if (fraction) {
        return Category::Fraction;
    }
    if (code.contains(QLatin1String("_(")) || code.contains(QLatin1String("* ")) || code.contains(QLatin1String("_-"))) {
        return Category::Accounting;
    }
    static const QString currencySymbols = QStringLiteral("$€£¥₹₽₩₺₪¢");
    for (const Token &t : s.tokens) {
        if (t.kind == Token::Kind::Literal) {
            for (QChar ch : t.text) {
                if (currencySymbols.contains(ch) || ch.category() == QChar::Symbol_Currency) {
                    return Category::Currency;
                }
            }
        }
    }
    bool hasDigits = false;
    for (const Token &t : s.tokens) {
        hasDigits |= isDigitKind(t.kind);
    }
    return hasDigits ? Category::Number : Category::Custom;
}

int decimalPlaces(const QString &code)
{
    if (code.isEmpty() || code.compare(QLatin1String("General"), Qt::CaseInsensitive) == 0) {
        return -1;
    }
    const Section s = parseSection(splitSections(code).first());
    int count = 0;
    bool afterDecimal = false;
    for (const Token &t : s.tokens) {
        if (t.kind == Token::Kind::Decimal) {
            afterDecimal = true;
        } else if (t.kind == Token::Kind::Exponent) {
            break;
        } else if (afterDecimal && isDigitKind(t.kind)) {
            ++count;
        }
    }
    return count;
}

static QString adjustSectionDecimals(const QString &section, int delta)
{
    // Work on the raw text, skipping quoted literals and brackets.
    qsizetype decimal = -1;
    qsizetype lastDigit = -1;
    qsizetype lastFracDigit = -1;
    bool inQuotes = false;
    bool inBracket = false;
    for (qsizetype i = 0; i < section.size(); ++i) {
        const QChar ch = section[i];
        if (ch == u'\\') {
            ++i;
            continue;
        }
        if (ch == u'"') {
            inQuotes = !inQuotes;
            continue;
        }
        if (inQuotes) {
            continue;
        }
        if (ch == u'[') {
            inBracket = true;
        } else if (ch == u']') {
            inBracket = false;
        }
        if (inBracket) {
            continue;
        }
        if ((ch == u'E' || ch == u'e') && i + 1 < section.size() && (section[i + 1] == u'+' || section[i + 1] == u'-')) {
            break;
        }
        if (ch == u'.' && decimal < 0) {
            decimal = i;
        } else if (ch == u'0' || ch == u'#' || ch == u'?') {
            lastDigit = i;
            if (decimal >= 0) {
                lastFracDigit = i;
            }
        }
    }
    QString s = section;
    if (delta > 0) {
        if (decimal >= 0) {
            s.insert((lastFracDigit >= 0 ? lastFracDigit : decimal) + 1, QStringLiteral("0"));
        } else if (lastDigit >= 0) {
            s.insert(lastDigit + 1, QStringLiteral(".0"));
        }
    } else if (delta < 0 && decimal >= 0) {
        if (lastFracDigit >= 0) {
            s.remove(lastFracDigit, 1);
            if (lastFracDigit == decimal + 1) {
                // That was the only decimal digit: drop the point too.
                s.remove(decimal, 1);
            }
        } else {
            s.remove(decimal, 1);
        }
    }
    return s;
}

QString adjustDecimals(const QString &code, int delta)
{
    if (code.isEmpty() || code.compare(QLatin1String("General"), Qt::CaseInsensitive) == 0) {
        return delta > 0 ? QStringLiteral("0.0") : QStringLiteral("0");
    }
    QStringList sections = splitSections(code);
    for (QString &s : sections) {
        if (!parseSection(s).isDate) {
            s = adjustSectionDecimals(s, delta);
        }
    }
    return sections.join(u';');
}

static QString decimalsSuffix(int decimals)
{
    return decimals > 0 ? u'.' + QString(decimals, u'0') : QString();
}

QString numberCode(int decimals, bool thousands)
{
    return (thousands ? QStringLiteral("#,##0") : QStringLiteral("0")) + decimalsSuffix(decimals);
}

static QString quotedSymbol(const QString &symbol)
{
    if (symbol == u"$") {
        return symbol;
    }
    return u'"' + symbol + u'"';
}

static bool currencyIsPrefix(const QLocale &locale)
{
    const QString sample = locale.toCurrencyString(1.0);
    const QString symbol = locale.currencySymbol();
    return sample.indexOf(symbol) <= 0 && !sample.endsWith(symbol);
}

QString currencyCode(const QLocale &locale, int decimals)
{
    QString symbol = locale.currencySymbol();
    if (symbol.isEmpty()) {
        symbol = QStringLiteral("$");
    }
    const QString number = QStringLiteral("#,##0") + decimalsSuffix(decimals);
    if (currencyIsPrefix(locale)) {
        return quotedSymbol(symbol) + number;
    }
    return number + QStringLiteral("\\ ") + quotedSymbol(symbol);
}

QString accountingCode(const QLocale &locale, int decimals)
{
    QString symbol = locale.currencySymbol();
    if (symbol.isEmpty()) {
        symbol = QStringLiteral("$");
    }
    const QString q = u'"' + symbol + u'"';
    const QString number = QStringLiteral("#,##0") + decimalsSuffix(decimals);
    const QString dashes = QStringLiteral("\"-\"") + QString(decimals, u'?');
    if (currencyIsPrefix(locale)) {
        return QStringLiteral("_(%1* %2_);_(%1* \\(%2\\);_(%1* %3_);_(@_)").arg(q, number, dashes);
    }
    return QStringLiteral("_-* %2\\ %1_-;\\-* %2\\ %1_-;_-* %3\\ %1_-;_-@_-").arg(q, number, dashes);
}

QString fromQtDateFormat(const QString &qtFormat)
{
    QString out;
    for (qsizetype i = 0; i < qtFormat.size(); ++i) {
        const QChar ch = qtFormat[i];
        if (ch == u'\'') {
            const qsizetype end = qtFormat.indexOf(u'\'', i + 1);
            const QString literal = qtFormat.mid(i + 1, (end < 0 ? qtFormat.size() : end) - i - 1);
            if (!literal.isEmpty()) {
                out += u'"' + literal + u'"';
            }
            i = end < 0 ? qtFormat.size() : end;
        } else if (ch == u'M') {
            out += u'm';
        } else if (ch == u'H') {
            out += u'h';
        } else if (ch == u'd' || ch == u'y' || ch == u'm' || ch == u'h' || ch == u's') {
            out += ch;
        } else if (ch == u'A' || ch == u'a') {
            if (i + 1 < qtFormat.size() && (qtFormat[i + 1] == u'P' || qtFormat[i + 1] == u'p')) {
                ++i;
            }
            out += QStringLiteral("AM/PM");
        } else if (ch == u't') {
            // Time zone — not representable; drop with a preceding space.
            if (out.endsWith(u' ')) {
                out.chop(1);
            }
        } else if (ch == u'z') {
            // milliseconds
            out += u'0';
        } else if (ch.isLetter()) {
            out += u'\\';
            out += ch;
        } else {
            out += ch;
        }
    }
    return out.trimmed();
}

QString shortDateCode(const QLocale &locale)
{
    QString code = fromQtDateFormat(locale.dateFormat(QLocale::ShortFormat));
    // Prefer four-digit years like Microsoft Excel.
    if (!code.contains(QLatin1String("yyy"))) {
        code.replace(QLatin1String("yy"), QLatin1String("yyyy"));
    }
    return code;
}

QString longDateCode(const QLocale &locale)
{
    return fromQtDateFormat(locale.dateFormat(QLocale::LongFormat));
}

QString timeCode(const QLocale &locale)
{
    return fromQtDateFormat(locale.timeFormat(QLocale::LongFormat));
}

QString percentCode(int decimals)
{
    return QStringLiteral("0") + decimalsSuffix(decimals) + u'%';
}

QString scientificCode(int decimals)
{
    return QStringLiteral("0") + decimalsSuffix(decimals) + QStringLiteral("E+00");
}

QString fractionCode()
{
    return QStringLiteral("# ?/?");
}

QString textCode()
{
    return QStringLiteral("@");
}

static const QHash<int, QString> &builtinTable()
{
    static const QHash<int, QString> table = {
        {0, QStringLiteral("General")},
        {1, QStringLiteral("0")},
        {2, QStringLiteral("0.00")},
        {3, QStringLiteral("#,##0")},
        {4, QStringLiteral("#,##0.00")},
        {5, QStringLiteral("\"$\"#,##0_);\\(\"$\"#,##0\\)")},
        {6, QStringLiteral("\"$\"#,##0_);[Red]\\(\"$\"#,##0\\)")},
        {7, QStringLiteral("\"$\"#,##0.00_);\\(\"$\"#,##0.00\\)")},
        {8, QStringLiteral("\"$\"#,##0.00_);[Red]\\(\"$\"#,##0.00\\)")},
        {9, QStringLiteral("0%")},
        {10, QStringLiteral("0.00%")},
        {11, QStringLiteral("0.00E+00")},
        {12, QStringLiteral("# ?/?")},
        {13, QStringLiteral("# ??/??")},
        {14, QStringLiteral("m/d/yyyy")},
        {15, QStringLiteral("d-mmm-yy")},
        {16, QStringLiteral("d-mmm")},
        {17, QStringLiteral("mmm-yy")},
        {18, QStringLiteral("h:mm AM/PM")},
        {19, QStringLiteral("h:mm:ss AM/PM")},
        {20, QStringLiteral("h:mm")},
        {21, QStringLiteral("h:mm:ss")},
        {22, QStringLiteral("m/d/yyyy h:mm")},
        {37, QStringLiteral("#,##0_);\\(#,##0\\)")},
        {38, QStringLiteral("#,##0_);[Red]\\(#,##0\\)")},
        {39, QStringLiteral("#,##0.00_);\\(#,##0.00\\)")},
        {40, QStringLiteral("#,##0.00_);[Red]\\(#,##0.00\\)")},
        {41, QStringLiteral("_(* #,##0_);_(* \\(#,##0\\);_(* \"-\"_);_(@_)")},
        {42, QStringLiteral("_(\"$\"* #,##0_);_(\"$\"* \\(#,##0\\);_(\"$\"* \"-\"_);_(@_)")},
        {43, QStringLiteral("_(* #,##0.00_);_(* \\(#,##0.00\\);_(* \"-\"??_);_(@_)")},
        {44, QStringLiteral("_(\"$\"* #,##0.00_);_(\"$\"* \\(#,##0.00\\);_(\"$\"* \"-\"??_);_(@_)")},
        {45, QStringLiteral("mm:ss")},
        {46, QStringLiteral("[h]:mm:ss")},
        {47, QStringLiteral("mm:ss.0")},
        {48, QStringLiteral("##0.0E+0")},
        {49, QStringLiteral("@")},
    };
    return table;
}

QString builtinCode(int id)
{
    return builtinTable().value(id);
}

int builtinId(const QString &code)
{
    const auto &table = builtinTable();
    for (auto it = table.cbegin(); it != table.cend(); ++it) {
        if (it.value() == code) {
            return it.key();
        }
    }
    return -1;
}

} // namespace NumberFormat
