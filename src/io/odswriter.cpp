/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "odswriter.h"

#include "core/formula/evaluator.h"
#include "core/numberformat.h"
#include "core/workbook.h"
#include "formulaconverter.h"
#include "kolumn_version.h"

#include <KLocalizedString>
#include <KZip>

#include <QBuffer>
#include <QDateTime>
#include <QFont>
#include <QGuiApplication>
#include <QXmlStreamWriter>

#include <cmath>

namespace
{

const QString NsOffice = QStringLiteral("urn:oasis:names:tc:opendocument:xmlns:office:1.0");
const QString NsStyle = QStringLiteral("urn:oasis:names:tc:opendocument:xmlns:style:1.0");
const QString NsText = QStringLiteral("urn:oasis:names:tc:opendocument:xmlns:text:1.0");
const QString NsTable = QStringLiteral("urn:oasis:names:tc:opendocument:xmlns:table:1.0");
const QString NsNumber = QStringLiteral("urn:oasis:names:tc:opendocument:xmlns:datastyle:1.0");
const QString NsFo = QStringLiteral("urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0");
const QString NsSvg = QStringLiteral("urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0");
const QString NsMeta = QStringLiteral("urn:oasis:names:tc:opendocument:xmlns:meta:1.0");
const QString NsDc = QStringLiteral("http://purl.org/dc/elements/1.1/");
const QString NsOf = QStringLiteral("urn:oasis:names:tc:opendocument:xmlns:of:1.2");
const QString NsConfig = QStringLiteral("urn:oasis:names:tc:opendocument:xmlns:config:1.0");
const QString NsManifest = QStringLiteral("urn:oasis:names:tc:opendocument:xmlns:manifest:1.0");
const QString NsTableOoo = QStringLiteral("http://openoffice.org/2009/table");
const QString NsXlink = QStringLiteral("http://www.w3.org/1999/xlink");

const QString OdsMime = QStringLiteral("application/vnd.oasis.opendocument.spreadsheet");

void declareNamespaces(QXmlStreamWriter &x)
{
    x.writeNamespace(NsOffice, QStringLiteral("office"));
    x.writeNamespace(NsStyle, QStringLiteral("style"));
    x.writeNamespace(NsText, QStringLiteral("text"));
    x.writeNamespace(NsTable, QStringLiteral("table"));
    x.writeNamespace(NsNumber, QStringLiteral("number"));
    x.writeNamespace(NsFo, QStringLiteral("fo"));
    x.writeNamespace(NsSvg, QStringLiteral("svg"));
    x.writeNamespace(NsOf, QStringLiteral("of"));
    x.writeNamespace(NsXlink, QStringLiteral("xlink"));
    x.writeNamespace(NsTableOoo, QStringLiteral("tableooo"));
}

QString pt(double points)
{
    return QString::number(points / 72.0, 'f', 4) + QStringLiteral("in");
}

QString colorName(const QColor &c)
{
    return c.name(QColor::HexRgb);
}

QString borderSpec(const CellBorder &b)
{
    if (b.isNone()) {
        return QStringLiteral("none");
    }
    QString width;
    QString style = QStringLiteral("solid");
    switch (b.style) {
    case CellBorder::Style::Hair:
        width = QStringLiteral("0.26pt");
        break;
    case CellBorder::Style::Thin:
        width = QStringLiteral("0.74pt");
        break;
    case CellBorder::Style::Medium:
        width = QStringLiteral("1.76pt");
        break;
    case CellBorder::Style::Thick:
        width = QStringLiteral("2.49pt");
        break;
    case CellBorder::Style::Dashed:
        width = QStringLiteral("0.74pt");
        style = QStringLiteral("dashed");
        break;
    case CellBorder::Style::Dotted:
        width = QStringLiteral("0.74pt");
        style = QStringLiteral("dotted");
        break;
    case CellBorder::Style::Double:
        width = QStringLiteral("2.01pt");
        style = QStringLiteral("double");
        break;
    case CellBorder::Style::None:
        break;
    }
    return width + u' ' + style + u' ' + (b.color.isValid() ? colorName(b.color) : QStringLiteral("#000000"));
}

/// Writes text as ODF paragraphs with <text:s>, <text:tab> for whitespace.
void writeParagraphs(QXmlStreamWriter &x, const QString &text)
{
    const QStringList lines = text.split(u'\n');
    for (const QString &line : lines) {
        x.writeStartElement(NsText, QStringLiteral("p"));
        QString run;
        qsizetype i = 0;
        while (i < line.size()) {
            const QChar ch = line[i];
            if (ch == u'\t') {
                x.writeCharacters(run);
                run.clear();
                x.writeEmptyElement(NsText, QStringLiteral("tab"));
                ++i;
            } else if (ch == u' ') {
                qsizetype j = i;
                while (j < line.size() && line[j] == u' ') {
                    ++j;
                }
                const qsizetype count = j - i;
                const bool leading = i == 0;
                if (!leading) {
                    run += u' ';
                }
                const qsizetype extra = leading ? count : count - 1;
                if (extra > 0) {
                    x.writeCharacters(run);
                    run.clear();
                    x.writeEmptyElement(NsText, QStringLiteral("s"));
                    if (extra > 1) {
                        x.writeAttribute(NsText, QStringLiteral("c"), QString::number(extra));
                    }
                }
                i = j;
            } else {
                run += ch;
                ++i;
            }
        }
        x.writeCharacters(run);
        x.writeEndElement();
    }
}

/// "13:30:15.123456789" (or "PT13H30M15.123456789S" for durations), keeping
/// sub-second precision so serial numbers survive a round trip exactly.
QString clockText(double seconds, bool duration)
{
    const qint64 hours = qint64(std::floor(seconds / 3600.0));
    seconds -= double(hours) * 3600.0;
    const qint64 minutes = qint64(std::floor(seconds / 60.0));
    seconds -= double(minutes) * 60.0;
    const double whole = std::floor(seconds);
    QString fraction = QString::number(seconds - whole, 'f', 9).mid(1); // ".123456789"
    while (fraction.endsWith(u'0')) {
        fraction.chop(1);
    }
    if (fraction == u".") {
        fraction.clear();
    }
    const QString sec = QStringLiteral("%1").arg(qint64(whole), 2, 10, QLatin1Char('0')) + fraction;
    if (duration) {
        return QStringLiteral("PT%1H%2M%3S").arg(hours, 2, 10, QLatin1Char('0')).arg(minutes, 2, 10, QLatin1Char('0')).arg(sec);
    }
    return QStringLiteral("%1:%2:%3").arg(hours, 2, 10, QLatin1Char('0')).arg(minutes, 2, 10, QLatin1Char('0')).arg(sec);
}

QStringList splitSections(const QString &code)
{
    QStringList sections;
    QString current;
    bool inQuotes = false;
    for (qsizetype i = 0; i < code.size(); ++i) {
        const QChar ch = code[i];
        if (ch == u'\\' && i + 1 < code.size()) {
            current += ch;
            current += code[++i];
            continue;
        }
        if (ch == u'"') {
            inQuotes = !inQuotes;
        }
        if (ch == u';' && !inQuotes) {
            sections.append(current);
            current.clear();
            continue;
        }
        current += ch;
    }
    sections.append(current);
    return sections;
}

struct FormatToken {
    enum class Kind {
        Literal,
        Number,
        CurrencySymbol,
        TextContent,
        Year,
        Month,
        Day,
        Hours,
        Minutes,
        Seconds,
        AmPm,
    };
    Kind kind;
    QString text;
    int count = 1;
    bool elapsed = false;
};

QList<FormatToken> tokenizeSection(const QString &s, QColor &color)
{
    QList<FormatToken> tokens;
    auto literal = [&](const QString &text) {
        if (!tokens.isEmpty() && tokens.last().kind == FormatToken::Kind::Literal) {
            tokens.last().text += text;
        } else {
            tokens.append({FormatToken::Kind::Literal, text});
        }
    };
    static const QString currencyChars = QStringLiteral("$€£¥₹₽₩₺₪¢");
    const qsizetype n = s.size();
    for (qsizetype i = 0; i < n; ++i) {
        const QChar ch = s[i];
        const QChar lower = ch.toLower();
        auto run = [&](QChar c) {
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
            const QString text = s.mid(i + 1, (end < 0 ? n : end) - i - 1);
            bool isCurrency = text.size() <= 3 && !text.isEmpty();
            for (QChar c : text) {
                isCurrency &= currencyChars.contains(c) || c.category() == QChar::Symbol_Currency;
            }
            if (isCurrency) {
                tokens.append({FormatToken::Kind::CurrencySymbol, text});
            } else {
                literal(text);
            }
            i = end < 0 ? n : end;
        } else if (ch == u'\\' && i + 1 < n) {
            literal(QString(s[++i]));
        } else if (ch == u'_' && i + 1 < n) {
            ++i;
            literal(QStringLiteral(" "));
        } else if (ch == u'*' && i + 1 < n) {
            ++i;
        } else if (ch == u'[') {
            const qsizetype end = s.indexOf(u']', i + 1);
            const QString inner = s.mid(i + 1, (end < 0 ? n : end) - i - 1);
            i = end < 0 ? n : end;
            const QString li = inner.toLower();
            if (li == u"h" || li == u"hh") {
                FormatToken t{FormatToken::Kind::Hours, QString(), int(li.size())};
                t.elapsed = true;
                tokens.append(t);
            } else if (li == u"mm" || li == u"m") {
                tokens.append({FormatToken::Kind::Minutes, QString(), int(li.size())});
            } else if (li == u"ss" || li == u"s") {
                tokens.append({FormatToken::Kind::Seconds, QString(), int(li.size())});
            } else if (inner.startsWith(u'$')) {
                const qsizetype dash = inner.indexOf(u'-');
                tokens.append({FormatToken::Kind::CurrencySymbol, inner.mid(1, dash < 0 ? -1 : dash - 1)});
            } else if (QColor::isValidColorName(inner)) {
                color = QColor::fromString(inner);
            }
        } else if (ch == u'0' || ch == u'#' || ch == u'?' || ((ch == u'.' || ch == u',') && i + 1 < n && QStringView(u"0#?").contains(s[i + 1]))) {
            qsizetype j = i;
            while (j < n) {
                const QChar c = s[j];
                if (QStringView(u"0#?,./").contains(c)) {
                    ++j;
                } else if ((c == u'E' || c == u'e') && j + 1 < n && (s[j + 1] == u'+' || s[j + 1] == u'-')) {
                    j += 2;
                } else if (c == u' ' && j + 1 < n && s[j + 1] == u'?' && s.mid(j).contains(u'/')) {
                    ++j; // "# ?/?"
                } else {
                    break;
                }
            }
            tokens.append({FormatToken::Kind::Number, s.mid(i, j - i)});
            i = j - 1;
        } else if (ch == u'@') {
            tokens.append({FormatToken::Kind::TextContent});
        } else if (s.mid(i, 5).compare(QLatin1String("AM/PM"), Qt::CaseInsensitive) == 0) {
            tokens.append({FormatToken::Kind::AmPm});
            i += 4;
        } else if (s.mid(i, 3).compare(QLatin1String("A/P"), Qt::CaseInsensitive) == 0) {
            tokens.append({FormatToken::Kind::AmPm});
            i += 2;
        } else if (lower == u'y') {
            tokens.append({FormatToken::Kind::Year, QString(), run(u'y')});
        } else if (lower == u'm') {
            tokens.append({FormatToken::Kind::Month, QString(), run(u'm')});
        } else if (lower == u'd') {
            tokens.append({FormatToken::Kind::Day, QString(), run(u'd')});
        } else if (lower == u'h') {
            tokens.append({FormatToken::Kind::Hours, QString(), run(u'h')});
        } else if (lower == u's') {
            tokens.append({FormatToken::Kind::Seconds, QString(), run(u's')});
        } else if (currencyChars.contains(ch) || ch.category() == QChar::Symbol_Currency) {
            tokens.append({FormatToken::Kind::CurrencySymbol, QString(ch)});
        } else if (s.mid(i, 7).compare(QLatin1String("General"), Qt::CaseInsensitive) == 0) {
            tokens.append({FormatToken::Kind::Number, QStringLiteral("General")});
            i += 6;
        } else {
            literal(QString(ch));
        }
    }
    // Resolve minutes vs months.
    auto isTimeKind = [](FormatToken::Kind k) {
        return k == FormatToken::Kind::Hours || k == FormatToken::Kind::Seconds;
    };
    for (qsizetype i = 0; i < tokens.size(); ++i) {
        if (tokens[i].kind != FormatToken::Kind::Month || tokens[i].count > 2) {
            continue;
        }
        bool minutes = false;
        for (qsizetype j = i - 1; j >= 0; --j) {
            if (tokens[j].kind != FormatToken::Kind::Literal) {
                minutes = tokens[j].kind == FormatToken::Kind::Hours;
                break;
            }
        }
        for (qsizetype j = i + 1; !minutes && j < tokens.size(); ++j) {
            if (tokens[j].kind != FormatToken::Kind::Literal) {
                minutes = isTimeKind(tokens[j].kind) && tokens[j].kind == FormatToken::Kind::Seconds;
                break;
            }
        }
        if (minutes) {
            tokens[i].kind = FormatToken::Kind::Minutes;
        }
    }
    return tokens;
}

void writeNumberPattern(QXmlStreamWriter &x, const QString &pattern)
{
    if (pattern == u"General") {
        x.writeEmptyElement(NsNumber, QStringLiteral("number"));
        x.writeAttribute(NsNumber, QStringLiteral("min-integer-digits"), QStringLiteral("1"));
        return;
    }
    const qsizetype slash = pattern.indexOf(u'/');
    if (slash >= 0) {
        const QString left = pattern.left(slash);
        const QString right = pattern.mid(slash + 1);
        const qsizetype space = left.lastIndexOf(u' ');
        const QString wholePart = space >= 0 ? left.left(space) : QString();
        const QString numerator = space >= 0 ? left.mid(space + 1) : left;
        x.writeEmptyElement(NsNumber, QStringLiteral("fraction"));
        x.writeAttribute(NsNumber, QStringLiteral("min-integer-digits"), QString::number(wholePart.count(u'0')));
        x.writeAttribute(NsNumber, QStringLiteral("min-numerator-digits"), QString::number(std::max<qsizetype>(1, numerator.size())));
        bool numeric = false;
        right.toInt(&numeric);
        if (numeric) {
            x.writeAttribute(NsNumber, QStringLiteral("denominator-value"), right);
        } else {
            x.writeAttribute(NsNumber, QStringLiteral("min-denominator-digits"), QString::number(std::max<qsizetype>(1, right.size())));
        }
        return;
    }
    QString mantissa = pattern;
    QString exponent;
    const qsizetype e = pattern.indexOf(u'E', Qt::CaseInsensitive);
    if (e >= 0) {
        mantissa = pattern.left(e);
        exponent = pattern.mid(e + 2);
    }
    const qsizetype dot = mantissa.indexOf(u'.');
    const QString intPart = dot >= 0 ? mantissa.left(dot) : mantissa;
    const QString fracPart = dot >= 0 ? mantissa.mid(dot + 1) : QString();
    int decimals = 0;
    int minDecimals = 0;
    for (QChar c : fracPart) {
        if (c == u'0' || c == u'#' || c == u'?') {
            ++decimals;
            if (c == u'0') {
                ++minDecimals;
            }
        }
    }
    const int minInt = int(intPart.count(u'0'));
    const bool grouping = intPart.contains(u',') && !intPart.endsWith(u',');

    if (e >= 0) {
        x.writeEmptyElement(NsNumber, QStringLiteral("scientific-number"));
        x.writeAttribute(NsNumber, QStringLiteral("decimal-places"), QString::number(decimals));
        x.writeAttribute(NsNumber, QStringLiteral("min-integer-digits"), QString::number(std::max(1, minInt)));
        x.writeAttribute(NsNumber, QStringLiteral("min-exponent-digits"), QString::number(std::max<qsizetype>(1, exponent.size())));
        return;
    }
    x.writeEmptyElement(NsNumber, QStringLiteral("number"));
    x.writeAttribute(NsNumber, QStringLiteral("decimal-places"), QString::number(decimals));
    if (minDecimals != decimals) {
        x.writeAttribute(NsNumber, QStringLiteral("min-decimal-places"), QString::number(minDecimals));
    }
    x.writeAttribute(NsNumber, QStringLiteral("min-integer-digits"), QString::number(minInt));
    if (grouping) {
        x.writeAttribute(NsNumber, QStringLiteral("grouping"), QStringLiteral("true"));
    }
    // Trailing commas scale by 1000 each.
    int scale = 0;
    for (qsizetype i = intPart.size() - 1; i >= 0 && intPart[i] == u','; --i) {
        ++scale;
    }
    if (scale > 0) {
        x.writeAttribute(NsNumber, QStringLiteral("display-factor"), QString::number(std::pow(1000.0, scale), 'f', 0));
    }
}

} // namespace

QString OdsWriter::columnStyleName(double width)
{
    auto it = m_columnStyles.constFind(width);
    if (it == m_columnStyles.constEnd()) {
        it = m_columnStyles.insert(width, QStringLiteral("co%1").arg(m_columnStyles.size() + 1));
    }
    return it.value();
}

QString OdsWriter::rowStyleName(double height, bool custom)
{
    const QPair<double, bool> key(height, custom);
    auto it = m_rowStyles.constFind(key);
    if (it == m_rowStyles.constEnd()) {
        it = m_rowStyles.insert(key, QStringLiteral("ro%1").arg(m_rowStyles.size() + 1));
    }
    return it.value();
}

void OdsWriter::collectStyles()
{
    m_fontFamilies.insert(m_workbook->defaultFontFamily().isEmpty() ? QGuiApplication::font().family() : m_workbook->defaultFontFamily());
    for (int i = 0; i < m_workbook->sheetCount(); ++i) {
        Sheet *sheet = m_workbook->sheet(i);
        columnStyleName(sheet->defaultColumnWidth());
        for (auto it = sheet->columnWidths().cbegin(); it != sheet->columnWidths().cend(); ++it) {
            columnStyleName(it.value());
        }
        rowStyleName(sheet->defaultRowHeight(), false);
        for (auto it = sheet->rowHeights().cbegin(); it != sheet->rowHeights().cend(); ++it) {
            rowStyleName(it.value(), true);
        }
        for (auto it = sheet->cells().cbegin(); it != sheet->cells().cend(); ++it) {
            const int id = it.value().styleId;
            if (id == 0 || m_cellStyleNames.contains(id)) {
                continue;
            }
            m_cellStyleNames.insert(id, QStringLiteral("ce%1").arg(m_cellStyleNames.size() + 1));
            const CellFormat &f = m_workbook->format(id);
            if (!f.fontFamily.isEmpty()) {
                m_fontFamilies.insert(f.fontFamily);
            }
            if (f.numberFormat.compare(QLatin1String("General"), Qt::CaseInsensitive) != 0 && !m_numberStyleNames.contains(f.numberFormat)) {
                m_numberStyleNames.insert(f.numberFormat, QStringLiteral("N%1").arg(m_numberStyleNames.size() + 100));
            }
        }
    }
}

void OdsWriter::writeFontFaces(QXmlStreamWriter &x) const
{
    x.writeStartElement(NsOffice, QStringLiteral("font-face-decls"));
    for (const QString &family : m_fontFamilies) {
        x.writeEmptyElement(NsStyle, QStringLiteral("font-face"));
        x.writeAttribute(NsStyle, QStringLiteral("name"), family);
        x.writeAttribute(NsSvg, QStringLiteral("font-family"), family.contains(u' ') ? u'\'' + family + u'\'' : family);
    }
    x.writeEndElement();
}

void OdsWriter::writeNumberStyle(QXmlStreamWriter &x, const QString &name, const QString &code) const
{
    QStringList sections = splitSections(code);
    if (sections.size() > 3) {
        sections = sections.mid(0, 3); // the text section has no ODF equivalent
    }

    auto writeSection = [&](const QString &styleName, const QString &section, const QList<QPair<QString, QString>> &maps) {
        QColor color;
        const QList<FormatToken> tokens = tokenizeSection(section, color);
        const NumberFormat::Category category = NumberFormat::category(section);
        bool hasDigits = false;
        bool elapsed = false;
        for (const FormatToken &t : tokens) {
            hasDigits |= t.kind == FormatToken::Kind::Number;
            elapsed |= t.elapsed;
        }
        QString element = QStringLiteral("number-style");
        switch (category) {
        case NumberFormat::Category::Date:
            element = QStringLiteral("date-style");
            break;
        case NumberFormat::Category::Time:
            element = QStringLiteral("time-style");
            break;
        case NumberFormat::Category::Percentage:
            element = QStringLiteral("percentage-style");
            break;
        case NumberFormat::Category::Currency:
        case NumberFormat::Category::Accounting:
            element = QStringLiteral("currency-style");
            break;
        case NumberFormat::Category::Text:
            element = QStringLiteral("text-style");
            break;
        default:
            if (!hasDigits && section.contains(u'@')) {
                element = QStringLiteral("text-style");
            }
            break;
        }
        x.writeStartElement(NsNumber, element);
        x.writeAttribute(NsStyle, QStringLiteral("name"), styleName);
        if (elapsed) {
            x.writeAttribute(NsNumber, QStringLiteral("truncate-on-overflow"), QStringLiteral("false"));
        }
        if (color.isValid()) {
            x.writeEmptyElement(NsStyle, QStringLiteral("text-properties"));
            x.writeAttribute(NsFo, QStringLiteral("color"), colorName(color));
        }
        const bool isDateOrTime = element == u"date-style" || element == u"time-style";
        for (qsizetype ti = 0; ti < tokens.size(); ++ti) {
            const FormatToken &t = tokens[ti];
            switch (t.kind) {
            case FormatToken::Kind::Literal:
                x.writeTextElement(NsNumber, QStringLiteral("text"), t.text);
                break;
            case FormatToken::Kind::Number:
                if (!isDateOrTime && element != u"text-style") {
                    writeNumberPattern(x, t.text);
                } else if (isDateOrTime && t.text.startsWith(u'.')) {
                    // fractional seconds after a seconds token are handled below
                } else {
                    x.writeTextElement(NsNumber, QStringLiteral("text"), t.text);
                }
                break;
            case FormatToken::Kind::CurrencySymbol:
                if (element == u"currency-style") {
                    x.writeTextElement(NsNumber, QStringLiteral("currency-symbol"), t.text);
                } else {
                    x.writeTextElement(NsNumber, QStringLiteral("text"), t.text);
                }
                break;
            case FormatToken::Kind::TextContent:
                x.writeEmptyElement(NsNumber, QStringLiteral("text-content"));
                break;
            case FormatToken::Kind::Year:
                x.writeEmptyElement(NsNumber, QStringLiteral("year"));
                if (t.count > 2) {
                    x.writeAttribute(NsNumber, QStringLiteral("style"), QStringLiteral("long"));
                }
                break;
            case FormatToken::Kind::Month:
                x.writeEmptyElement(NsNumber, QStringLiteral("month"));
                if (t.count == 2 || t.count == 4) {
                    x.writeAttribute(NsNumber, QStringLiteral("style"), QStringLiteral("long"));
                }
                if (t.count >= 3) {
                    x.writeAttribute(NsNumber, QStringLiteral("textual"), QStringLiteral("true"));
                }
                break;
            case FormatToken::Kind::Day:
                if (t.count >= 3) {
                    x.writeEmptyElement(NsNumber, QStringLiteral("day-of-week"));
                    if (t.count >= 4) {
                        x.writeAttribute(NsNumber, QStringLiteral("style"), QStringLiteral("long"));
                    }
                } else {
                    x.writeEmptyElement(NsNumber, QStringLiteral("day"));
                    if (t.count == 2) {
                        x.writeAttribute(NsNumber, QStringLiteral("style"), QStringLiteral("long"));
                    }
                }
                break;
            case FormatToken::Kind::Hours:
                x.writeEmptyElement(NsNumber, QStringLiteral("hours"));
                if (t.count >= 2) {
                    x.writeAttribute(NsNumber, QStringLiteral("style"), QStringLiteral("long"));
                }
                break;
            case FormatToken::Kind::Minutes:
                x.writeEmptyElement(NsNumber, QStringLiteral("minutes"));
                if (t.count >= 2) {
                    x.writeAttribute(NsNumber, QStringLiteral("style"), QStringLiteral("long"));
                }
                break;
            case FormatToken::Kind::Seconds: {
                x.writeEmptyElement(NsNumber, QStringLiteral("seconds"));
                if (t.count >= 2) {
                    x.writeAttribute(NsNumber, QStringLiteral("style"), QStringLiteral("long"));
                }
                // ".00" right after the seconds: fractional seconds
                if (ti + 1 < tokens.size() && tokens[ti + 1].kind == FormatToken::Kind::Number && tokens[ti + 1].text.startsWith(u'.')) {
                    x.writeAttribute(NsNumber, QStringLiteral("decimal-places"), QString::number(tokens[ti + 1].text.count(u'0')));
                }
                break;
            }
            case FormatToken::Kind::AmPm:
                x.writeEmptyElement(NsNumber, QStringLiteral("am-pm"));
                break;
            }
        }
        for (const auto &map : maps) {
            x.writeEmptyElement(NsStyle, QStringLiteral("map"));
            x.writeAttribute(NsStyle, QStringLiteral("condition"), map.first);
            x.writeAttribute(NsStyle, QStringLiteral("apply-style-name"), map.second);
        }
        x.writeEndElement();
    };

    if (sections.size() == 1) {
        writeSection(name, sections[0], {});
    } else if (sections.size() == 2) {
        writeSection(name + QStringLiteral("P0"), sections[0], {});
        writeSection(name, sections[1], {{QStringLiteral("value()>=0"), name + QStringLiteral("P0")}});
    } else {
        writeSection(name + QStringLiteral("P0"), sections[0], {});
        writeSection(name + QStringLiteral("P1"), sections[1], {});
        writeSection(name,
                     sections[2],
                     {{QStringLiteral("value()>0"), name + QStringLiteral("P0")}, {QStringLiteral("value()<0"), name + QStringLiteral("P1")}});
    }
}

void OdsWriter::writeCellStyle(QXmlStreamWriter &x, const QString &name, const CellFormat &f) const
{
    x.writeStartElement(NsStyle, QStringLiteral("style"));
    x.writeAttribute(NsStyle, QStringLiteral("name"), name);
    x.writeAttribute(NsStyle, QStringLiteral("family"), QStringLiteral("table-cell"));
    x.writeAttribute(NsStyle, QStringLiteral("parent-style-name"), QStringLiteral("Default"));
    if (f.numberFormat.compare(QLatin1String("General"), Qt::CaseInsensitive) != 0) {
        x.writeAttribute(NsStyle, QStringLiteral("data-style-name"), m_numberStyleNames.value(f.numberFormat));
    }

    // table-cell-properties
    x.writeEmptyElement(NsStyle, QStringLiteral("table-cell-properties"));
    if (f.fillColor.isValid()) {
        x.writeAttribute(NsFo, QStringLiteral("background-color"), colorName(f.fillColor));
    }
    if (f.hasBorders()) {
        if (f.leftBorder == f.rightBorder && f.leftBorder == f.topBorder && f.leftBorder == f.bottomBorder) {
            x.writeAttribute(NsFo, QStringLiteral("border"), borderSpec(f.leftBorder));
        } else {
            x.writeAttribute(NsFo, QStringLiteral("border-left"), borderSpec(f.leftBorder));
            x.writeAttribute(NsFo, QStringLiteral("border-right"), borderSpec(f.rightBorder));
            x.writeAttribute(NsFo, QStringLiteral("border-top"), borderSpec(f.topBorder));
            x.writeAttribute(NsFo, QStringLiteral("border-bottom"), borderSpec(f.bottomBorder));
        }
    }
    if (f.wrapText) {
        x.writeAttribute(NsFo, QStringLiteral("wrap-option"), QStringLiteral("wrap"));
    }
    if (f.shrinkToFit) {
        x.writeAttribute(NsStyle, QStringLiteral("shrink-to-fit"), QStringLiteral("true"));
    }
    switch (f.verticalAlignment) {
    case CellFormat::VerticalAlignment::Top:
        x.writeAttribute(NsStyle, QStringLiteral("vertical-align"), QStringLiteral("top"));
        break;
    case CellFormat::VerticalAlignment::Center:
        x.writeAttribute(NsStyle, QStringLiteral("vertical-align"), QStringLiteral("middle"));
        break;
    default:
        break;
    }
    if (f.rotation != 0 && f.rotation != 255) {
        x.writeAttribute(NsStyle, QStringLiteral("rotation-angle"), QString::number(f.rotation < 0 ? 360 + f.rotation : f.rotation));
    }
    if (f.horizontalAlignment != CellFormat::HorizontalAlignment::General) {
        x.writeAttribute(NsStyle, QStringLiteral("text-align-source"), QStringLiteral("fix"));
    }
    if (f.horizontalAlignment == CellFormat::HorizontalAlignment::Fill) {
        x.writeAttribute(NsStyle, QStringLiteral("repeat-content"), QStringLiteral("true"));
    }
    if (!f.locked || f.hidden) {
        x.writeAttribute(NsStyle, QStringLiteral("cell-protect"), !f.locked ? QStringLiteral("none") : QStringLiteral("formula-hidden"));
    }

    // paragraph-properties
    QString textAlign;
    switch (f.horizontalAlignment) {
    case CellFormat::HorizontalAlignment::Left:
        textAlign = QStringLiteral("start");
        break;
    case CellFormat::HorizontalAlignment::Center:
    case CellFormat::HorizontalAlignment::CenterAcrossSelection:
        textAlign = QStringLiteral("center");
        break;
    case CellFormat::HorizontalAlignment::Right:
        textAlign = QStringLiteral("end");
        break;
    case CellFormat::HorizontalAlignment::Justify:
        textAlign = QStringLiteral("justify");
        break;
    default:
        break;
    }
    if (!textAlign.isEmpty() || f.indent) {
        x.writeEmptyElement(NsStyle, QStringLiteral("paragraph-properties"));
        if (!textAlign.isEmpty()) {
            x.writeAttribute(NsFo, QStringLiteral("text-align"), textAlign);
        }
        if (f.indent) {
            x.writeAttribute(NsFo, QStringLiteral("margin-left"), pt(f.indent * 9.0));
        }
    }

    // text-properties
    const bool hasText =
        !f.fontFamily.isEmpty() || f.fontSize > 0 || f.bold || f.italic || f.underline != CellFormat::Underline::None || f.strikeOut || f.textColor.isValid();
    if (hasText) {
        x.writeEmptyElement(NsStyle, QStringLiteral("text-properties"));
        if (!f.fontFamily.isEmpty()) {
            x.writeAttribute(NsStyle, QStringLiteral("font-name"), f.fontFamily);
        }
        if (f.fontSize > 0) {
            x.writeAttribute(NsFo, QStringLiteral("font-size"), QString::number(f.fontSize) + QStringLiteral("pt"));
        }
        if (f.bold) {
            x.writeAttribute(NsFo, QStringLiteral("font-weight"), QStringLiteral("bold"));
            x.writeAttribute(NsStyle, QStringLiteral("font-weight-asian"), QStringLiteral("bold"));
            x.writeAttribute(NsStyle, QStringLiteral("font-weight-complex"), QStringLiteral("bold"));
        }
        if (f.italic) {
            x.writeAttribute(NsFo, QStringLiteral("font-style"), QStringLiteral("italic"));
            x.writeAttribute(NsStyle, QStringLiteral("font-style-asian"), QStringLiteral("italic"));
            x.writeAttribute(NsStyle, QStringLiteral("font-style-complex"), QStringLiteral("italic"));
        }
        if (f.underline != CellFormat::Underline::None) {
            x.writeAttribute(NsStyle, QStringLiteral("text-underline-style"), QStringLiteral("solid"));
            x.writeAttribute(NsStyle, QStringLiteral("text-underline-width"), QStringLiteral("auto"));
            x.writeAttribute(NsStyle, QStringLiteral("text-underline-color"), QStringLiteral("font-color"));
            if (f.underline == CellFormat::Underline::Double) {
                x.writeAttribute(NsStyle, QStringLiteral("text-underline-type"), QStringLiteral("double"));
            }
        }
        if (f.strikeOut) {
            x.writeAttribute(NsStyle, QStringLiteral("text-line-through-style"), QStringLiteral("solid"));
        }
        if (f.textColor.isValid()) {
            x.writeAttribute(NsFo, QStringLiteral("color"), colorName(f.textColor));
        }
    }
    x.writeEndElement();
}

void OdsWriter::writeAutomaticStyles(QXmlStreamWriter &x)
{
    x.writeStartElement(NsOffice, QStringLiteral("automatic-styles"));

    for (auto it = m_columnStyles.cbegin(); it != m_columnStyles.cend(); ++it) {
        x.writeStartElement(NsStyle, QStringLiteral("style"));
        x.writeAttribute(NsStyle, QStringLiteral("name"), it.value());
        x.writeAttribute(NsStyle, QStringLiteral("family"), QStringLiteral("table-column"));
        x.writeEmptyElement(NsStyle, QStringLiteral("table-column-properties"));
        x.writeAttribute(NsFo, QStringLiteral("break-before"), QStringLiteral("auto"));
        x.writeAttribute(NsStyle, QStringLiteral("column-width"), pt(it.key()));
        x.writeEndElement();
    }
    for (auto it = m_rowStyles.cbegin(); it != m_rowStyles.cend(); ++it) {
        x.writeStartElement(NsStyle, QStringLiteral("style"));
        x.writeAttribute(NsStyle, QStringLiteral("name"), it.value());
        x.writeAttribute(NsStyle, QStringLiteral("family"), QStringLiteral("table-row"));
        x.writeEmptyElement(NsStyle, QStringLiteral("table-row-properties"));
        x.writeAttribute(NsStyle, QStringLiteral("row-height"), pt(it.key().first));
        x.writeAttribute(NsFo, QStringLiteral("break-before"), QStringLiteral("auto"));
        x.writeAttribute(NsStyle, QStringLiteral("use-optimal-row-height"), it.key().second ? QStringLiteral("false") : QStringLiteral("true"));
        x.writeEndElement();
    }
    for (int i = 0; i < m_workbook->sheetCount(); ++i) {
        const Sheet *sheet = m_workbook->sheet(i);
        x.writeStartElement(NsStyle, QStringLiteral("style"));
        x.writeAttribute(NsStyle, QStringLiteral("name"), QStringLiteral("ta%1").arg(i + 1));
        x.writeAttribute(NsStyle, QStringLiteral("family"), QStringLiteral("table"));
        x.writeAttribute(NsStyle, QStringLiteral("master-page-name"), QStringLiteral("Default"));
        x.writeEmptyElement(NsStyle, QStringLiteral("table-properties"));
        x.writeAttribute(NsTable, QStringLiteral("display"), sheet->isHidden() ? QStringLiteral("false") : QStringLiteral("true"));
        x.writeAttribute(NsStyle, QStringLiteral("writing-mode"), QStringLiteral("lr-tb"));
        if (sheet->tabColor().isValid()) {
            x.writeAttribute(NsTableOoo, QStringLiteral("tab-color"), colorName(sheet->tabColor()));
        }
        x.writeEndElement();
    }
    for (auto it = m_numberStyleNames.cbegin(); it != m_numberStyleNames.cend(); ++it) {
        writeNumberStyle(x, it.value(), it.key());
    }
    for (auto it = m_cellStyleNames.cbegin(); it != m_cellStyleNames.cend(); ++it) {
        writeCellStyle(x, it.value(), m_workbook->format(it.key()));
    }
    x.writeEndElement();
}

void OdsWriter::writeCell(QXmlStreamWriter &x, Sheet *sheet, int row, int column, int repeat, const CellRange &merge)
{
    const Cell *cell = sheet->cell(row, column);
    x.writeStartElement(NsTable, QStringLiteral("table-cell"));
    if (cell && cell->styleId) {
        x.writeAttribute(NsTable, QStringLiteral("style-name"), m_cellStyleNames.value(cell->styleId));
    }
    if (repeat > 1) {
        x.writeAttribute(NsTable, QStringLiteral("number-columns-repeated"), QString::number(repeat));
    }
    if (merge.isValid()) {
        x.writeAttribute(NsTable, QStringLiteral("number-columns-spanned"), QString::number(merge.columnCount()));
        x.writeAttribute(NsTable, QStringLiteral("number-rows-spanned"), QString::number(merge.rowCount()));
    }
    if (!cell || !cell->hasContent()) {
        x.writeEndElement();
        return;
    }
    if (cell->hasFormula()) {
        x.writeAttribute(NsTable, QStringLiteral("formula"), FormulaConverter::toOpenFormula(cell->formula));
        if (cell->preferFileValue) {
            // Matrix (array) formula: keep it one, with its original extent.
            const CellPosition here(row, column);
            const CellRange range = cell->arrayRange.isValid() && cell->arrayRange.topLeft() == here ? cell->arrayRange : CellRange(here);
            x.writeAttribute(NsTable, QStringLiteral("number-matrix-columns-spanned"), QString::number(range.columnCount()));
            x.writeAttribute(NsTable, QStringLiteral("number-matrix-rows-spanned"), QString::number(range.rowCount()));
        }
    }
    const Value &v = cell->value;
    const CellFormat &format = m_workbook->format(cell->styleId);
    QString display;
    switch (v.type()) {
    case Value::Type::Number: {
        const NumberFormat::Category category = NumberFormat::category(format.numberFormat);
        const double n = v.asNumber();
        if (category == NumberFormat::Category::Date && n >= 0) {
            const QDate date = Formula::serialToDate(n, m_workbook->date1904());
            const double frac = n - std::floor(n);
            x.writeAttribute(NsOffice, QStringLiteral("value-type"), QStringLiteral("date"));
            x.writeAttribute(NsOffice,
                             QStringLiteral("date-value"),
                             frac == 0.0 ? date.toString(Qt::ISODate) : date.toString(Qt::ISODate) + u'T' + clockText(frac * 86400.0, false));
        } else if (category == NumberFormat::Category::Time && n >= 0) {
            x.writeAttribute(NsOffice, QStringLiteral("value-type"), QStringLiteral("time"));
            x.writeAttribute(NsOffice, QStringLiteral("time-value"), clockText(n * 86400.0, true));
        } else {
            QString type = QStringLiteral("float");
            if (category == NumberFormat::Category::Percentage) {
                type = QStringLiteral("percentage");
            } else if (category == NumberFormat::Category::Currency || category == NumberFormat::Category::Accounting) {
                type = QStringLiteral("currency");
            }
            x.writeAttribute(NsOffice, QStringLiteral("value-type"), type);
            x.writeAttribute(NsOffice, QStringLiteral("value"), QString::number(n, 'g', 17));
        }
        display = NumberFormat::format(v, format.numberFormat, QLocale(), m_workbook->date1904()).text;
        break;
    }
    case Value::Type::Boolean:
        x.writeAttribute(NsOffice, QStringLiteral("value-type"), QStringLiteral("boolean"));
        x.writeAttribute(NsOffice, QStringLiteral("boolean-value"), v.asBoolean() ? QStringLiteral("true") : QStringLiteral("false"));
        display = v.toText();
        break;
    case Value::Type::Text:
        x.writeAttribute(NsOffice, QStringLiteral("value-type"), QStringLiteral("string"));
        if (cell->hasFormula()) {
            x.writeAttribute(NsOffice, QStringLiteral("string-value"), v.asText());
        }
        display = v.asText();
        break;
    case Value::Type::Error:
        x.writeAttribute(NsOffice, QStringLiteral("value-type"), QStringLiteral("string"));
        x.writeAttribute(NsOffice, QStringLiteral("string-value"), QString());
        display = v.toText();
        break;
    case Value::Type::Empty:
        break;
    }
    if (!display.isEmpty() || v.isText()) {
        writeParagraphs(x, display);
    }
    x.writeEndElement();
}

void OdsWriter::writeTable(QXmlStreamWriter &x, Sheet *sheet)
{
    const int index = m_workbook->indexOf(sheet);
    x.writeStartElement(NsTable, QStringLiteral("table"));
    x.writeAttribute(NsTable, QStringLiteral("name"), sheet->name());
    x.writeAttribute(NsTable, QStringLiteral("style-name"), QStringLiteral("ta%1").arg(index + 1));

    const CellRange used = sheet->usedRange();
    int lastColumn = used.isValid() ? used.right : 0;
    int lastRow = used.isValid() ? used.bottom : 0;
    for (auto it = sheet->columnWidths().cbegin(); it != sheet->columnWidths().cend(); ++it) {
        lastColumn = std::max(lastColumn, it.key());
    }
    for (int c : sheet->hiddenColumns()) {
        lastColumn = std::max(lastColumn, c);
    }
    for (auto it = sheet->rowHeights().cbegin(); it != sheet->rowHeights().cend(); ++it) {
        lastRow = std::max(lastRow, it.key());
    }
    for (int r : sheet->hiddenRows()) {
        lastRow = std::max(lastRow, r);
    }
    QHash<quint64, CellRange> mergeOrigins;
    QSet<quint64> covered;
    QSet<int> mergeRows;
    for (const CellRange &m : sheet->merges()) {
        lastColumn = std::max(lastColumn, m.right);
        lastRow = std::max(lastRow, m.bottom);
        mergeOrigins.insert(Sheet::key(m.top, m.left), m);
        for (int r = m.top; r <= m.bottom; ++r) {
            mergeRows.insert(r);
            for (int c = m.left; c <= m.right; ++c) {
                if (r != m.top || c != m.left) {
                    covered.insert(Sheet::key(r, c));
                }
            }
        }
    }

    // Columns
    for (int c = 0; c <= lastColumn;) {
        const QString style = columnStyleName(sheet->columnWidth(c));
        const bool hidden = sheet->isColumnHidden(c);
        int repeat = 1;
        while (c + repeat <= lastColumn && columnStyleName(sheet->columnWidth(c + repeat)) == style && sheet->isColumnHidden(c + repeat) == hidden) {
            ++repeat;
        }
        x.writeEmptyElement(NsTable, QStringLiteral("table-column"));
        x.writeAttribute(NsTable, QStringLiteral("style-name"), style);
        if (repeat > 1) {
            x.writeAttribute(NsTable, QStringLiteral("number-columns-repeated"), QString::number(repeat));
        }
        if (hidden) {
            x.writeAttribute(NsTable, QStringLiteral("visibility"), QStringLiteral("collapse"));
        }
        x.writeAttribute(NsTable, QStringLiteral("default-cell-style-name"), QStringLiteral("Default"));
        c += repeat;
    }

    // Group cells by row.
    QMap<int, QMap<int, const Cell *>> rows;
    for (auto it = sheet->cells().cbegin(); it != sheet->cells().cend(); ++it) {
        const CellPosition pos = Sheet::positionFromKey(it.key());
        rows[pos.row].insert(pos.column, &it.value());
    }

    auto rowIsPlain = [&](int r) {
        return !rows.contains(r) && !mergeRows.contains(r) && !sheet->hasCustomRowHeight(r) && !sheet->isRowHidden(r);
    };

    for (int r = 0; r <= lastRow;) {
        if (rowIsPlain(r)) {
            int repeat = 1;
            while (r + repeat <= lastRow && rowIsPlain(r + repeat)) {
                ++repeat;
            }
            x.writeStartElement(NsTable, QStringLiteral("table-row"));
            x.writeAttribute(NsTable, QStringLiteral("style-name"), rowStyleName(sheet->defaultRowHeight(), false));
            if (repeat > 1) {
                x.writeAttribute(NsTable, QStringLiteral("number-rows-repeated"), QString::number(repeat));
            }
            x.writeEmptyElement(NsTable, QStringLiteral("table-cell"));
            x.writeAttribute(NsTable, QStringLiteral("number-columns-repeated"), QString::number(lastColumn + 1));
            x.writeEndElement();
            r += repeat;
            continue;
        }

        x.writeStartElement(NsTable, QStringLiteral("table-row"));
        x.writeAttribute(NsTable, QStringLiteral("style-name"), rowStyleName(sheet->rowHeight(r), sheet->hasCustomRowHeight(r)));
        if (sheet->isRowHidden(r)) {
            const AutoFilter &filter = sheet->autoFilter();
            const bool filtered = filter.isFiltered() && r > filter.range.top && r <= filter.range.bottom;
            x.writeAttribute(NsTable, QStringLiteral("visibility"), filtered ? QStringLiteral("filter") : QStringLiteral("collapse"));
        }
        const QMap<int, const Cell *> rowCells = rows.value(r);
        for (int c = 0; c <= lastColumn;) {
            const quint64 key = Sheet::key(r, c);
            if (covered.contains(key)) {
                int repeat = 1;
                while (c + repeat <= lastColumn && covered.contains(Sheet::key(r, c + repeat)) && !rowCells.contains(c + repeat) && !rowCells.contains(c)) {
                    ++repeat;
                }
                const Cell *cell = rowCells.value(c);
                x.writeEmptyElement(NsTable, QStringLiteral("covered-table-cell"));
                if (repeat > 1) {
                    x.writeAttribute(NsTable, QStringLiteral("number-columns-repeated"), QString::number(repeat));
                }
                if (cell && cell->styleId) {
                    x.writeAttribute(NsTable, QStringLiteral("style-name"), m_cellStyleNames.value(cell->styleId));
                }
                c += repeat;
                continue;
            }
            if (rowCells.contains(c) || mergeOrigins.contains(key)) {
                writeCell(x, sheet, r, c, 1, mergeOrigins.value(key));
                ++c;
                continue;
            }
            int repeat = 1;
            while (c + repeat <= lastColumn && !rowCells.contains(c + repeat) && !covered.contains(Sheet::key(r, c + repeat))
                   && !mergeOrigins.contains(Sheet::key(r, c + repeat))) {
                ++repeat;
            }
            writeCell(x, sheet, r, c, repeat, CellRange());
            c += repeat;
        }
        x.writeEndElement();
        ++r;
    }
    x.writeEndElement(); // table
}

void OdsWriter::writeDatabaseRanges(QXmlStreamWriter &x)
{
    // An AutoFilter is an anonymous database range with filter buttons.
    bool open = false;
    for (int i = 0; i < m_workbook->sheetCount(); ++i) {
        Sheet *sheet = m_workbook->sheet(i);
        const AutoFilter &filter = sheet->autoFilter();
        if (!filter.isValid()) {
            continue;
        }
        if (!open) {
            x.writeStartElement(NsTable, QStringLiteral("database-ranges"));
            open = true;
        }
        QString name = sheet->name();
        if (name.contains(u'\'') || name.contains(u' ') || name.contains(u'.') || name.contains(u':')) {
            name = u'\'' + name.replace(u'\'', QLatin1String("''")) + u'\'';
        }
        const CellRange &r = filter.range;
        x.writeStartElement(NsTable, QStringLiteral("database-range"));
        x.writeAttribute(NsTable, QStringLiteral("name"), QStringLiteral("__Anonymous_Sheet_DB__%1").arg(i));
        x.writeAttribute(NsTable,
                         QStringLiteral("target-range-address"),
                         QStringLiteral("%1.%2:%1.%3").arg(name, CellPosition(r.top, r.left).toString(), CellPosition(r.bottom, r.right).toString()));
        x.writeAttribute(NsTable, QStringLiteral("display-filter-buttons"), QStringLiteral("true"));

        const auto writeCriterion = [&](int field, const FilterCriterion &criterion) {
            static const char *const operators[] = {"=", "!=", ">", ">=", "<", "<="};
            x.writeEmptyElement(NsTable, QStringLiteral("filter-condition"));
            x.writeAttribute(NsTable, QStringLiteral("field-number"), QString::number(field));
            if (criterion.value.trimmed().isEmpty()) {
                x.writeAttribute(NsTable, QStringLiteral("value"), QString());
                x.writeAttribute(NsTable,
                                 QStringLiteral("operator"),
                                 criterion.op == FilterCriterion::Operator::NotEqual ? QStringLiteral("!empty") : QStringLiteral("empty"));
                return;
            }
            bool numeric = false;
            criterion.value.toDouble(&numeric);
            x.writeAttribute(NsTable, QStringLiteral("value"), criterion.value);
            x.writeAttribute(NsTable, QStringLiteral("operator"), QLatin1String(operators[int(criterion.op)]));
            if (numeric) {
                x.writeAttribute(NsTable, QStringLiteral("data-type"), QStringLiteral("number"));
            }
        };
        const auto writeColumn = [&](int field, const FilterColumn &column, bool insideAnd) {
            if (column.type == FilterColumn::Type::Custom) {
                // Two conditions joined by And blend into the enclosing And.
                const bool group = column.criteria.size() > 1 && !(column.matchAll && insideAnd);
                if (group) {
                    x.writeStartElement(NsTable, column.matchAll ? QStringLiteral("filter-and") : QStringLiteral("filter-or"));
                }
                for (const FilterCriterion &criterion : column.criteria) {
                    writeCriterion(field, criterion);
                }
                if (group) {
                    x.writeEndElement();
                }
                return;
            }
            // The ticked values; ticked years, months and days become the dates they stand for.
            QStringList values = column.values;
            if (!column.dateGroups.isEmpty()) {
                FilterColumn dates;
                dates.dateGroups = column.dateGroups;
                QSet<QString> seen(values.cbegin(), values.cend());
                const int bottom = std::min(r.bottom, sheet->usedRange().bottom);
                for (int row = r.top + 1; row <= bottom; ++row) {
                    const QString text = m_workbook->displayText(sheet, row, r.left + field);
                    if (!seen.contains(text) && dates.matches(m_workbook->cellValue(sheet, row, r.left + field), text, m_workbook->date1904())) {
                        seen.insert(text);
                        values.append(text);
                    }
                }
            }
            if (column.blanks) {
                values.append(QString());
            }
            x.writeStartElement(NsTable, QStringLiteral("filter-condition"));
            x.writeAttribute(NsTable, QStringLiteral("field-number"), QString::number(field));
            x.writeAttribute(NsTable, QStringLiteral("value"), values.value(0));
            x.writeAttribute(NsTable, QStringLiteral("operator"), QStringLiteral("="));
            for (const QString &value : std::as_const(values)) {
                x.writeEmptyElement(NsTable, QStringLiteral("filter-set-item"));
                x.writeAttribute(NsTable, QStringLiteral("value"), value);
            }
            x.writeEndElement();
        };
        if (filter.isFiltered()) {
            x.writeStartElement(NsTable, QStringLiteral("filter"));
            const bool several = filter.columns.size() > 1
                || (filter.columns.first().type == FilterColumn::Type::Custom && filter.columns.first().matchAll && filter.columns.first().criteria.size() > 1);
            if (several) {
                x.writeStartElement(NsTable, QStringLiteral("filter-and"));
            }
            for (auto it = filter.columns.cbegin(); it != filter.columns.cend(); ++it) {
                writeColumn(it.key(), it.value(), several);
            }
            if (several) {
                x.writeEndElement();
            }
            x.writeEndElement(); // filter
        }
        x.writeEndElement(); // database-range
    }
    if (open) {
        x.writeEndElement();
    }
}

QByteArray OdsWriter::content()
{
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    QXmlStreamWriter x(&buffer);
    x.writeStartDocument();
    declareNamespaces(x);
    x.writeStartElement(NsOffice, QStringLiteral("document-content"));
    x.writeAttribute(NsOffice, QStringLiteral("version"), QStringLiteral("1.3"));
    writeFontFaces(x);
    writeAutomaticStyles(x);
    x.writeStartElement(NsOffice, QStringLiteral("body"));
    x.writeStartElement(NsOffice, QStringLiteral("spreadsheet"));
    x.writeStartElement(NsTable, QStringLiteral("calculation-settings"));
    x.writeAttribute(NsTable, QStringLiteral("automatic-find-labels"), QStringLiteral("false"));
    x.writeAttribute(NsTable, QStringLiteral("use-regular-expressions"), QStringLiteral("false"));
    x.writeAttribute(NsTable, QStringLiteral("use-wildcards"), QStringLiteral("true"));
    if (m_workbook->date1904()) {
        x.writeEmptyElement(NsTable, QStringLiteral("null-date"));
        x.writeAttribute(NsTable, QStringLiteral("date-value"), QStringLiteral("1904-01-01"));
    }
    x.writeEndElement();
    for (int i = 0; i < m_workbook->sheetCount(); ++i) {
        writeTable(x, m_workbook->sheet(i));
    }
    writeDatabaseRanges(x);
    x.writeEndElement(); // spreadsheet
    x.writeEndElement(); // body
    x.writeEndElement(); // document-content
    x.writeEndDocument();
    return data;
}

QByteArray OdsWriter::styles() const
{
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    QXmlStreamWriter x(&buffer);
    x.writeStartDocument();
    declareNamespaces(x);
    x.writeStartElement(NsOffice, QStringLiteral("document-styles"));
    x.writeAttribute(NsOffice, QStringLiteral("version"), QStringLiteral("1.3"));
    writeFontFaces(x);

    const QString family = m_workbook->defaultFontFamily().isEmpty() ? QGuiApplication::font().family() : m_workbook->defaultFontFamily();
    const double size = m_workbook->defaultFontSize() > 0 ? m_workbook->defaultFontSize() : 11.0;

    x.writeStartElement(NsOffice, QStringLiteral("styles"));
    x.writeStartElement(NsStyle, QStringLiteral("default-style"));
    x.writeAttribute(NsStyle, QStringLiteral("family"), QStringLiteral("table-cell"));
    x.writeEmptyElement(NsStyle, QStringLiteral("text-properties"));
    x.writeAttribute(NsStyle, QStringLiteral("font-name"), family);
    x.writeAttribute(NsFo, QStringLiteral("font-size"), QString::number(size) + QStringLiteral("pt"));
    x.writeEndElement();
    x.writeStartElement(NsStyle, QStringLiteral("style"));
    x.writeAttribute(NsStyle, QStringLiteral("name"), QStringLiteral("Default"));
    x.writeAttribute(NsStyle, QStringLiteral("family"), QStringLiteral("table-cell"));
    x.writeEmptyElement(NsStyle, QStringLiteral("text-properties"));
    x.writeAttribute(NsStyle, QStringLiteral("font-name"), family);
    x.writeAttribute(NsFo, QStringLiteral("font-size"), QString::number(size) + QStringLiteral("pt"));
    x.writeEndElement();
    x.writeEndElement(); // styles

    // Page layout from the first sheet's page setup.
    const PageSetup setup = m_workbook->sheetCount() ? m_workbook->sheet(0)->pageSetup() : PageSetup();
    x.writeStartElement(NsOffice, QStringLiteral("automatic-styles"));
    x.writeStartElement(NsStyle, QStringLiteral("page-layout"));
    x.writeAttribute(NsStyle, QStringLiteral("name"), QStringLiteral("pm1"));
    x.writeEmptyElement(NsStyle, QStringLiteral("page-layout-properties"));
    x.writeAttribute(NsStyle,
                     QStringLiteral("print-orientation"),
                     setup.orientation == QPageLayout::Landscape ? QStringLiteral("landscape") : QStringLiteral("portrait"));
    x.writeAttribute(NsFo, QStringLiteral("margin-left"), QString::number(setup.margins.left()) + QStringLiteral("in"));
    x.writeAttribute(NsFo, QStringLiteral("margin-right"), QString::number(setup.margins.right()) + QStringLiteral("in"));
    x.writeAttribute(NsFo, QStringLiteral("margin-top"), QString::number(setup.margins.top()) + QStringLiteral("in"));
    x.writeAttribute(NsFo, QStringLiteral("margin-bottom"), QString::number(setup.margins.bottom()) + QStringLiteral("in"));
    QStringList print;
    if (setup.printGridlines) {
        print << QStringLiteral("grid");
    }
    if (setup.printHeadings) {
        print << QStringLiteral("headers");
    }
    print << QStringLiteral("objects") << QStringLiteral("charts") << QStringLiteral("drawings");
    x.writeAttribute(NsStyle, QStringLiteral("print"), print.join(u' '));
    if (setup.scale != 100) {
        x.writeAttribute(NsStyle, QStringLiteral("scale-to"), QString::number(setup.scale) + u'%');
    }
    x.writeEndElement(); // page-layout
    x.writeEndElement(); // automatic-styles

    x.writeStartElement(NsOffice, QStringLiteral("master-styles"));
    x.writeEmptyElement(NsStyle, QStringLiteral("master-page"));
    x.writeAttribute(NsStyle, QStringLiteral("name"), QStringLiteral("Default"));
    x.writeAttribute(NsStyle, QStringLiteral("page-layout-name"), QStringLiteral("pm1"));
    x.writeEndElement();

    x.writeEndElement(); // document-styles
    x.writeEndDocument();
    return data;
}

QByteArray OdsWriter::meta() const
{
    const DocumentProperties &p = m_workbook->properties();
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    QXmlStreamWriter x(&buffer);
    x.writeStartDocument();
    x.writeNamespace(NsOffice, QStringLiteral("office"));
    x.writeNamespace(NsMeta, QStringLiteral("meta"));
    x.writeNamespace(NsDc, QStringLiteral("dc"));
    x.writeStartElement(NsOffice, QStringLiteral("document-meta"));
    x.writeAttribute(NsOffice, QStringLiteral("version"), QStringLiteral("1.3"));
    x.writeStartElement(NsOffice, QStringLiteral("meta"));
    x.writeTextElement(NsMeta, QStringLiteral("generator"), QStringLiteral("Kolumn/") + QStringLiteral(KOLUMN_VERSION_STRING));
    auto text = [&](const QString &ns, const QString &name, const QString &value) {
        if (!value.isEmpty()) {
            x.writeTextElement(ns, name, value);
        }
    };
    text(NsDc, QStringLiteral("title"), p.title);
    text(NsDc, QStringLiteral("subject"), p.subject);
    text(NsDc, QStringLiteral("description"), p.description);
    text(NsMeta, QStringLiteral("initial-creator"), p.creator);
    text(NsDc, QStringLiteral("creator"), p.lastModifiedBy);
    if (!p.keywords.isEmpty()) {
        for (const QString &k : p.keywords.split(u',', Qt::SkipEmptyParts)) {
            x.writeTextElement(NsMeta, QStringLiteral("keyword"), k.trimmed());
        }
    }
    if (p.created.isValid()) {
        x.writeTextElement(NsMeta, QStringLiteral("creation-date"), p.created.toString(Qt::ISODate));
    }
    if (p.modified.isValid()) {
        x.writeTextElement(NsDc, QStringLiteral("date"), p.modified.toString(Qt::ISODate));
    }
    x.writeEndElement();
    x.writeEndElement();
    x.writeEndDocument();
    return data;
}

QByteArray OdsWriter::settings() const
{
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    QXmlStreamWriter x(&buffer);
    x.writeStartDocument();
    x.writeNamespace(NsOffice, QStringLiteral("office"));
    x.writeNamespace(NsConfig, QStringLiteral("config"));
    x.writeStartElement(NsOffice, QStringLiteral("document-settings"));
    x.writeAttribute(NsOffice, QStringLiteral("version"), QStringLiteral("1.3"));
    x.writeStartElement(NsOffice, QStringLiteral("settings"));
    x.writeStartElement(NsConfig, QStringLiteral("config-item-set"));
    x.writeAttribute(NsConfig, QStringLiteral("name"), QStringLiteral("ooo:view-settings"));
    x.writeStartElement(NsConfig, QStringLiteral("config-item-map-indexed"));
    x.writeAttribute(NsConfig, QStringLiteral("name"), QStringLiteral("Views"));
    x.writeStartElement(NsConfig, QStringLiteral("config-item-map-entry"));

    auto item = [&](const QString &name, const QString &type, const QString &value) {
        x.writeStartElement(NsConfig, QStringLiteral("config-item"));
        x.writeAttribute(NsConfig, QStringLiteral("name"), name);
        x.writeAttribute(NsConfig, QStringLiteral("type"), type);
        x.writeCharacters(value);
        x.writeEndElement();
    };
    item(QStringLiteral("ViewId"), QStringLiteral("string"), QStringLiteral("view1"));
    x.writeStartElement(NsConfig, QStringLiteral("config-item-map-named"));
    x.writeAttribute(NsConfig, QStringLiteral("name"), QStringLiteral("Tables"));
    for (int i = 0; i < m_workbook->sheetCount(); ++i) {
        const Sheet *sheet = m_workbook->sheet(i);
        x.writeStartElement(NsConfig, QStringLiteral("config-item-map-entry"));
        x.writeAttribute(NsConfig, QStringLiteral("name"), sheet->name());
        item(QStringLiteral("CursorPositionX"), QStringLiteral("int"), QString::number(sheet->activeCell().column));
        item(QStringLiteral("CursorPositionY"), QStringLiteral("int"), QString::number(sheet->activeCell().row));
        item(QStringLiteral("ZoomValue"), QStringLiteral("int"), QString::number(sheet->zoom()));
        if (sheet->frozenColumns() > 0 || sheet->frozenRows() > 0) {
            const QString cols = QString::number(sheet->frozenColumns());
            const QString rows = QString::number(sheet->frozenRows());
            item(QStringLiteral("HorizontalSplitMode"), QStringLiteral("short"), sheet->frozenColumns() ? QStringLiteral("2") : QStringLiteral("0"));
            item(QStringLiteral("VerticalSplitMode"), QStringLiteral("short"), sheet->frozenRows() ? QStringLiteral("2") : QStringLiteral("0"));
            item(QStringLiteral("HorizontalSplitPosition"), QStringLiteral("int"), cols);
            item(QStringLiteral("VerticalSplitPosition"), QStringLiteral("int"), rows);
            item(QStringLiteral("ActiveSplitRange"), QStringLiteral("short"), QStringLiteral("2"));
            item(QStringLiteral("PositionLeft"), QStringLiteral("int"), QStringLiteral("0"));
            item(QStringLiteral("PositionRight"), QStringLiteral("int"), cols);
            item(QStringLiteral("PositionTop"), QStringLiteral("int"), QStringLiteral("0"));
            item(QStringLiteral("PositionBottom"), QStringLiteral("int"), rows);
        }
        item(QStringLiteral("ShowGrid"), QStringLiteral("boolean"), sheet->showGridlines() ? QStringLiteral("true") : QStringLiteral("false"));
        item(QStringLiteral("HasColumnRowHeaders"), QStringLiteral("boolean"), sheet->showHeadings() ? QStringLiteral("true") : QStringLiteral("false"));
        x.writeEndElement();
    }
    x.writeEndElement(); // Tables
    int active = 0;
    while (active < m_workbook->sheetCount() - 1 && m_workbook->sheet(active)->isHidden()) {
        ++active;
    }
    item(QStringLiteral("ActiveTable"), QStringLiteral("string"), m_workbook->sheet(active)->name());
    x.writeEndElement(); // map-entry
    x.writeEndElement(); // Views
    x.writeEndElement(); // config-item-set
    x.writeEndElement(); // settings
    x.writeEndElement(); // document-settings
    x.writeEndDocument();
    return data;
}

QByteArray OdsWriter::manifest() const
{
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    QXmlStreamWriter x(&buffer);
    x.writeStartDocument();
    x.writeNamespace(NsManifest, QStringLiteral("manifest"));
    x.writeStartElement(NsManifest, QStringLiteral("manifest"));
    x.writeAttribute(NsManifest, QStringLiteral("version"), QStringLiteral("1.3"));
    auto entry = [&](const QString &path, const QString &type) {
        x.writeEmptyElement(NsManifest, QStringLiteral("file-entry"));
        x.writeAttribute(NsManifest, QStringLiteral("full-path"), path);
        if (path == u"/") {
            x.writeAttribute(NsManifest, QStringLiteral("version"), QStringLiteral("1.3"));
        }
        x.writeAttribute(NsManifest, QStringLiteral("media-type"), type);
    };
    entry(QStringLiteral("/"), OdsMime);
    entry(QStringLiteral("content.xml"), QStringLiteral("text/xml"));
    entry(QStringLiteral("styles.xml"), QStringLiteral("text/xml"));
    entry(QStringLiteral("meta.xml"), QStringLiteral("text/xml"));
    entry(QStringLiteral("settings.xml"), QStringLiteral("text/xml"));
    x.writeEndElement();
    x.writeEndDocument();
    return data;
}

DocumentIO::Result OdsWriter::write(QIODevice *device, Workbook *workbook)
{
    DocumentIO::Result result;
    m_workbook = workbook;
    m_cellStyleNames.clear();
    m_numberStyleNames.clear();
    m_columnStyles.clear();
    m_rowStyles.clear();
    m_fontFamilies.clear();
    collectStyles();

    KZip zip(device);
    if (!zip.open(QIODevice::WriteOnly)) {
        result.errorMessage = i18n("Could not create the file: %1", zip.errorString());
        return result;
    }
    // ODF requires "mimetype" to be the first entry, stored uncompressed.
    zip.setCompression(KZip::NoCompression);
    bool ok = zip.writeFile(QStringLiteral("mimetype"), OdsMime.toLatin1());
    zip.setCompression(KZip::DeflateCompression);
    ok &= zip.writeFile(QStringLiteral("content.xml"), content());
    ok &= zip.writeFile(QStringLiteral("styles.xml"), styles());
    ok &= zip.writeFile(QStringLiteral("meta.xml"), meta());
    ok &= zip.writeFile(QStringLiteral("settings.xml"), settings());
    ok &= zip.writeFile(QStringLiteral("META-INF/manifest.xml"), manifest());
    if (!ok || !zip.close()) {
        result.errorMessage = i18n("Could not write the file: %1", zip.errorString());
        return result;
    }
    result.success = true;
    return result;
}
