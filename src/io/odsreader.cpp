/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "odsreader.h"

#include "core/formula/evaluator.h"
#include "core/workbook.h"
#include "formulaconverter.h"
#include "kolumn_core_debug.h"
#include "xmlhelpers.h"

#include <KLocalizedString>

#include <QDateTime>
#include <QRegularExpression>
#include <QXmlStreamReader>

#include <cmath>

using namespace XmlHelpers;

namespace
{

// Repeat counts above this are treated as "the rest of the sheet".
constexpr int LargeRepeat = 4096;

CellBorder parseBorder(const QString &spec)
{
    CellBorder border;
    if (spec.isEmpty() || spec == u"none" || spec == u"hidden") {
        return border;
    }
    const QStringList parts = spec.split(u' ', Qt::SkipEmptyParts);
    double width = 0.75;
    QString style = QStringLiteral("solid");
    for (const QString &p : parts) {
        if (p.startsWith(u'#')) {
            border.color = QColor(p);
        } else if (p.front().isDigit() || p.front() == u'.') {
            width = lengthToPoints(p);
        } else {
            style = p;
        }
    }
    if (style == u"none" || style == u"hidden") {
        return CellBorder();
    }
    if (style == u"double") {
        border.style = CellBorder::Style::Double;
    } else if (style == u"dashed" || style == u"dash-dot" || style == u"dash-dot-dot" || style == u"fine-dashed") {
        border.style = CellBorder::Style::Dashed;
    } else if (style == u"dotted") {
        border.style = CellBorder::Style::Dotted;
    } else if (width <= 0.3) {
        border.style = CellBorder::Style::Hair;
    } else if (width <= 1.0) {
        border.style = CellBorder::Style::Thin;
    } else if (width <= 2.0) {
        border.style = CellBorder::Style::Medium;
    } else {
        border.style = CellBorder::Style::Thick;
    }
    if (border.color == QColor(Qt::black)) {
        border.color = QColor(); // automatic
    }
    return border;
}

double parseDuration(const QString &value)
{
    // ISO 8601 duration as used by office:time-value: PT12H30M15.5S (may include days: P1DT2H)
    static const QRegularExpression rx(QStringLiteral(R"(^-?P(?:(\d+)D)?(?:T(?:(\d+)H)?(?:(\d+)M)?(?:([\d.]+)S)?)?$)"));
    const QRegularExpressionMatch m = rx.match(value);
    if (!m.hasMatch()) {
        return 0.0;
    }
    const double seconds = m.captured(1).toDouble() * 86400 + m.captured(2).toDouble() * 3600 + m.captured(3).toDouble() * 60 + m.captured(4).toDouble();
    return (value.startsWith(u'-') ? -seconds : seconds) / 86400.0;
}

QString quoteLiteral(const QString &text)
{
    if (text.isEmpty()) {
        return QString();
    }
    // Characters that Microsoft Excel shows literally without quotes.
    static const QString plain = QStringLiteral(" -+/():$,.!^&'~{}<>=");
    bool simple = true;
    for (QChar ch : text) {
        if (!plain.contains(ch)) {
            simple = false;
            break;
        }
    }
    if (simple) {
        return text;
    }
    QString escaped = text;
    escaped.replace(u'"', QStringLiteral("\\\""));
    return u'"' + escaped + u'"';
}

QString colorDirective(const QString &color)
{
    const QColor c(color);
    if (!c.isValid()) {
        return QString();
    }
    static const struct {
        QRgb rgb;
        const char *name;
    } names[] = {{0xff0000, "Red"},
                 {0x0000ff, "Blue"},
                 {0x00ff00, "Green"},
                 {0x000000, "Black"},
                 {0xffffff, "White"},
                 {0xffff00, "Yellow"},
                 {0xff00ff, "Magenta"},
                 {0x00ffff, "Cyan"}};
    for (const auto &n : names) {
        if ((c.rgb() & 0xffffff) == n.rgb) {
            return u'[' + QString::fromLatin1(n.name) + u']';
        }
    }
    return QStringLiteral("[Red]"); // closest commonly used directive
}

} // namespace

QByteArray OdsReader::readPart(const QString &path) const
{
    return m_package.read(path);
}

void OdsReader::readNumberStyle(QXmlStreamReader &xml)
{
    const QString name = attribute(xml, u"name");
    const QStringView kind = xml.name();
    const QString endName = kind.toString();
    const bool isPercentage = kind == u"percentage-style";
    const bool isTime = kind == u"time-style";
    const bool elapsed = isTime && attribute(xml, u"truncate-on-overflow") == u"false";
    bool firstHours = true;

    NumberStyle style;
    QString code;
    QString color;
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isEndElement() && xml.name() == endName) {
            break;
        }
        if (!xml.isStartElement()) {
            continue;
        }
        const QStringView e = xml.name();
        const bool longStyle = attribute(xml, u"style") == u"long";
        if (e == u"number") {
            const int decimals = hasAttribute(xml, u"decimal-places") ? attribute(xml, u"decimal-places").toInt() : 0;
            const int minDecimals = hasAttribute(xml, u"min-decimal-places") ? attribute(xml, u"min-decimal-places").toInt() : decimals;
            const int minInt = hasAttribute(xml, u"min-integer-digits") ? attribute(xml, u"min-integer-digits").toInt() : 1;
            const bool grouping = toBool(attribute(xml, u"grouping"));
            QString integer = minInt > 0 ? QString(minInt, u'0') : QStringLiteral("#");
            if (grouping) {
                while (integer.size() < 4) {
                    integer.prepend(u'#');
                }
                integer.insert(integer.size() - 3, u',');
            }
            code += integer;
            if (decimals > 0) {
                code += u'.' + QString(minDecimals, u'0') + QString(decimals - minDecimals, u'#');
            }
            xml.skipCurrentElement();
        } else if (e == u"scientific-number") {
            const int decimals = attribute(xml, u"decimal-places").toInt();
            const int minInt = hasAttribute(xml, u"min-integer-digits") ? attribute(xml, u"min-integer-digits").toInt() : 1;
            const int expDigits = hasAttribute(xml, u"min-exponent-digits") ? attribute(xml, u"min-exponent-digits").toInt() : 2;
            code += QString(std::max(1, minInt), u'0');
            if (decimals > 0) {
                code += u'.' + QString(decimals, u'0');
            }
            code += QStringLiteral("E+") + QString(std::max(1, expDigits), u'0');
            xml.skipCurrentElement();
        } else if (e == u"fraction") {
            const int minInt = attribute(xml, u"min-integer-digits").toInt();
            const int numDigits = std::max(1, attribute(xml, u"min-numerator-digits").toInt());
            const QString fixed = attribute(xml, u"denominator-value");
            const int denDigits = std::max(1, attribute(xml, u"min-denominator-digits").toInt());
            code += (minInt > 0 ? QString(minInt, u'0') : QStringLiteral("#")) + u' ' + QString(numDigits, u'?') + u'/'
                + (fixed.isEmpty() ? QString(denDigits, u'?') : fixed);
            xml.skipCurrentElement();
        } else if (e == u"text") {
            const QString text = xml.readElementText();
            if (isPercentage && text.contains(u'%')) {
                QString t = text;
                const qsizetype pct = t.indexOf(u'%');
                code += quoteLiteral(t.left(pct)) + u'%' + quoteLiteral(t.mid(pct + 1));
            } else {
                code += quoteLiteral(text);
            }
        } else if (e == u"currency-symbol") {
            const QString symbol = xml.readElementText();
            code += symbol == u"$" ? symbol : u'"' + symbol + u'"';
        } else if (e == u"text-content") {
            code += u'@';
            xml.skipCurrentElement();
        } else if (e == u"day") {
            code += longStyle ? QStringLiteral("dd") : QStringLiteral("d");
            xml.skipCurrentElement();
        } else if (e == u"month") {
            const bool textual = toBool(attribute(xml, u"textual"));
            code += textual ? (longStyle ? QStringLiteral("mmmm") : QStringLiteral("mmm")) : (longStyle ? QStringLiteral("mm") : QStringLiteral("m"));
            xml.skipCurrentElement();
        } else if (e == u"year") {
            code += longStyle ? QStringLiteral("yyyy") : QStringLiteral("yy");
            xml.skipCurrentElement();
        } else if (e == u"day-of-week") {
            code += longStyle ? QStringLiteral("dddd") : QStringLiteral("ddd");
            xml.skipCurrentElement();
        } else if (e == u"hours") {
            const QString h = longStyle ? QStringLiteral("hh") : QStringLiteral("h");
            code += (elapsed && firstHours) ? u'[' + h + u']' : h;
            firstHours = false;
            xml.skipCurrentElement();
        } else if (e == u"minutes") {
            code += longStyle ? QStringLiteral("mm") : QStringLiteral("m");
            xml.skipCurrentElement();
        } else if (e == u"seconds") {
            code += longStyle ? QStringLiteral("ss") : QStringLiteral("s");
            const int decimals = attribute(xml, u"decimal-places").toInt();
            if (decimals > 0) {
                code += u'.' + QString(decimals, u'0');
            }
            xml.skipCurrentElement();
        } else if (e == u"am-pm") {
            code += QStringLiteral("AM/PM");
            xml.skipCurrentElement();
        } else if (e == u"boolean") {
            code += QStringLiteral("\"TRUE\";\"TRUE\";\"FALSE\"");
            xml.skipCurrentElement();
        } else if (e == u"text-properties") {
            color = attribute(xml, u"color");
            xml.skipCurrentElement();
        } else if (e == u"map") {
            style.maps.append({attribute(xml, u"condition"), attribute(xml, u"apply-style-name")});
            xml.skipCurrentElement();
        }
    }
    if (!color.isEmpty()) {
        code.prepend(colorDirective(color));
    }
    if (code.isEmpty()) {
        code = QStringLiteral("General");
    }
    style.code = code;
    m_numberStyles.insert(name, style);
}

QString OdsReader::numberFormatCode(const QString &dataStyleName, int depth) const
{
    const auto it = m_numberStyles.constFind(dataStyleName);
    if (it == m_numberStyles.constEnd() || depth > 4) {
        return QStringLiteral("General");
    }
    const NumberStyle &style = it.value();
    if (style.maps.isEmpty()) {
        return style.code;
    }
    // ODF: the style's own content applies when no map condition matches.
    // Microsoft Excel: "positive;negative;zero;text".
    QString positive;
    QString negative;
    for (const auto &map : style.maps) {
        const QString condition = QString(map.first).remove(u' ');
        const QString code = numberFormatCode(map.second, depth + 1);
        if (condition.contains(QLatin1String(">=0")) || condition.contains(QLatin1String(">0"))) {
            positive = code;
        } else if (condition.contains(QLatin1String("<0"))) {
            negative = code;
        }
    }
    if (!positive.isEmpty() && !negative.isEmpty()) {
        return positive + u';' + negative + u';' + style.code;
    }
    if (!positive.isEmpty()) {
        return positive + u';' + style.code;
    }
    return style.code;
}

void OdsReader::readStyles(QXmlStreamReader &xml, bool automatic)
{
    Q_UNUSED(automatic)
    const QString endName = xml.name().toString();
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isEndElement() && xml.name() == endName) {
            return;
        }
        if (!xml.isStartElement()) {
            continue;
        }
        const QStringView e = xml.name();
        if (e.endsWith(u"-style") && e != u"default-style" && xml.namespaceUri() == u"urn:oasis:names:tc:opendocument:xmlns:datastyle:1.0") {
            readNumberStyle(xml);
            continue;
        }
        if (e != u"style" && e != u"default-style") {
            continue;
        }
        const QString family = attribute(xml, u"family");
        const QString name = e == u"default-style" ? QString() : attribute(xml, u"name");
        Properties props;
        if (hasAttribute(xml, u"parent-style-name")) {
            props.insert(QStringLiteral("parent-style-name"), attribute(xml, u"parent-style-name"));
        }
        if (hasAttribute(xml, u"data-style-name")) {
            props.insert(QStringLiteral("data-style-name"), attribute(xml, u"data-style-name"));
        }
        const QString styleEnd = e.toString();
        while (!xml.atEnd()) {
            xml.readNext();
            if (xml.isEndElement() && xml.name() == styleEnd) {
                break;
            }
            if (xml.isStartElement()) {
                if (xml.name() == u"map") {
                    continue; // conditional styles are not supported
                }
                for (const QXmlStreamAttribute &a : xml.attributes()) {
                    props.insert(a.name().toString(), a.value().toString());
                }
            }
        }
        if (family == u"table-cell") {
            m_cellStyles.insert(name, props);
        } else if (family == u"table-column") {
            if (props.contains(QStringLiteral("column-width"))) {
                m_columnWidths.insert(name, lengthToPoints(props.value(QStringLiteral("column-width"))));
            }
        } else if (family == u"table-row") {
            if (props.contains(QStringLiteral("row-height"))) {
                m_rowHeights.insert(name, lengthToPoints(props.value(QStringLiteral("row-height"))));
            }
            m_rowOptimal.insert(name, toBool(props.value(QStringLiteral("use-optimal-row-height"))));
        } else if (family == u"table") {
            m_tableStyles.insert(name, props);
        }
    }
}

OdsReader::Properties OdsReader::resolvedProperties(const QString &styleName, int depth) const
{
    Properties result;
    if (depth > 8) {
        return result;
    }
    const auto it = m_cellStyles.constFind(styleName);
    if (it == m_cellStyles.constEnd()) {
        return depth == 0 ? m_cellStyles.value(QString()) : result;
    }
    const QString parent = it.value().value(QStringLiteral("parent-style-name"));
    result = parent.isEmpty() ? m_cellStyles.value(QString()) : resolvedProperties(parent, depth + 1);
    for (auto p = it.value().cbegin(); p != it.value().cend(); ++p) {
        result.insert(p.key(), p.value());
    }
    return result;
}

int OdsReader::styleIdFor(const QString &cellStyleName)
{
    const auto cached = m_styleIds.constFind(cellStyleName);
    if (cached != m_styleIds.constEnd()) {
        return cached.value();
    }
    const Properties p = resolvedProperties(cellStyleName.isEmpty() ? QStringLiteral("Default") : cellStyleName);
    const Properties defaults = m_cellStyles.value(QString());

    CellFormat f;
    auto value = [&](const char *key) {
        return p.value(QString::fromLatin1(key));
    };

    QString family = value("font-name");
    family = m_fontFaces.value(family, family);
    if (family.isEmpty()) {
        family = value("font-family");
    }
    family.remove(u'\'');
    if (!family.isEmpty() && family != m_workbook->defaultFontFamily()) {
        f.fontFamily = family;
    }
    if (!value("font-size").isEmpty()) {
        const double size = lengthToPoints(value("font-size"));
        if (size > 0 && std::fabs(size - m_workbook->defaultFontSize()) > 0.01) {
            f.fontSize = size;
        }
    }
    f.bold = value("font-weight") == u"bold" || value("font-weight").toInt() >= 600;
    f.italic = value("font-style") == u"italic" || value("font-style") == u"oblique";
    const QString underline = value("text-underline-style");
    if (!underline.isEmpty() && underline != u"none") {
        f.underline = value("text-underline-type") == u"double" ? CellFormat::Underline::Double : CellFormat::Underline::Single;
    }
    const QString strike = value("text-line-through-style");
    f.strikeOut = !strike.isEmpty() && strike != u"none";
    const QString color = value("color");
    if (!color.isEmpty() && color != u"#000000" && QColor(color).isValid()) {
        f.textColor = QColor(color);
    }
    const QString background = value("background-color");
    if (!background.isEmpty() && background != u"transparent" && QColor(background).isValid()) {
        f.fillColor = QColor(background);
    }

    const QString align = value("text-align");
    const bool fixedAlign = value("text-align-source") != u"value-type";
    if (fixedAlign || value("text-align-source").isEmpty()) {
        if (align == u"center") {
            f.horizontalAlignment = CellFormat::HorizontalAlignment::Center;
        } else if (align == u"end" || align == u"right") {
            f.horizontalAlignment = CellFormat::HorizontalAlignment::Right;
        } else if (align == u"start" || align == u"left") {
            f.horizontalAlignment = value("text-align-source") == u"fix" ? CellFormat::HorizontalAlignment::Left : CellFormat::HorizontalAlignment::General;
        } else if (align == u"justify") {
            f.horizontalAlignment = CellFormat::HorizontalAlignment::Justify;
        }
    }
    if (value("repeat-content") == u"true") {
        f.horizontalAlignment = CellFormat::HorizontalAlignment::Fill;
    }
    const QString valign = value("vertical-align");
    if (valign == u"top") {
        f.verticalAlignment = CellFormat::VerticalAlignment::Top;
    } else if (valign == u"middle") {
        f.verticalAlignment = CellFormat::VerticalAlignment::Center;
    }
    f.wrapText = value("wrap-option") == u"wrap";
    f.shrinkToFit = toBool(value("shrink-to-fit"));
    if (!value("rotation-angle").isEmpty()) {
        int angle = int(value("rotation-angle").remove(QLatin1String("deg")).toDouble());
        if (angle > 180) {
            angle -= 360;
        }
        f.rotation = std::clamp(angle, -90, 90);
    }
    if (!value("margin-left").isEmpty()) {
        // Microsoft Excel indents in steps of ~3 character widths (≈ 9 pt).
        f.indent = int(std::round(lengthToPoints(value("margin-left")) / 9.0));
    }

    const CellBorder all = parseBorder(value("border"));
    f.leftBorder = p.contains(QStringLiteral("border-left")) ? parseBorder(value("border-left")) : all;
    f.rightBorder = p.contains(QStringLiteral("border-right")) ? parseBorder(value("border-right")) : all;
    f.topBorder = p.contains(QStringLiteral("border-top")) ? parseBorder(value("border-top")) : all;
    f.bottomBorder = p.contains(QStringLiteral("border-bottom")) ? parseBorder(value("border-bottom")) : all;

    if (!value("data-style-name").isEmpty()) {
        f.numberFormat = numberFormatCode(value("data-style-name"));
    }
    if (value("cell-protect") == u"none") {
        f.locked = false;
    } else if (value("cell-protect").contains(QLatin1String("formula-hidden"))) {
        f.hidden = true;
    }

    const int id = m_workbook->internFormat(f);
    m_styleIds.insert(cellStyleName, id);
    return id;
}

QString OdsReader::readParagraphs(QXmlStreamReader &xml)
{
    // Called on a table:table-cell start element; reads its text paragraphs.
    QStringList paragraphs;
    QString current;
    int depth = 0;
    bool inParagraph = false;
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement()) {
            ++depth;
            const QStringView e = xml.name();
            if (e == u"p" || e == u"h") {
                inParagraph = true;
                current.clear();
            } else if (e == u"s") {
                const int count = hasAttribute(xml, u"c") ? attribute(xml, u"c").toInt() : 1;
                current += QString(count, u' ');
            } else if (e == u"tab") {
                current += u'\t';
            } else if (e == u"line-break") {
                current += u'\n';
            } else if (e == u"annotation" || e == u"note-citation") {
                xml.skipCurrentElement();
                --depth;
            }
        } else if (xml.isCharacters() && inParagraph) {
            current += xml.text();
        } else if (xml.isEndElement()) {
            if (depth == 0) {
                break; // end of the cell
            }
            --depth;
            if (xml.name() == u"p" || xml.name() == u"h") {
                paragraphs.append(current);
                inParagraph = false;
            }
        }
    }
    return paragraphs.join(u'\n');
}

void OdsReader::readTable(QXmlStreamReader &xml)
{
    Sheet *sheet = m_workbook->appendSheet(attribute(xml, u"name"));
    const Properties tableStyle = m_tableStyles.value(attribute(xml, u"style-name"));
    if (tableStyle.value(QStringLiteral("display")) == u"false") {
        sheet->setHidden(true);
    }
    const QString tabColor = tableStyle.value(QStringLiteral("tab-color"));
    if (!tabColor.isEmpty()) {
        sheet->setTabColor(QColor(tabColor));
    }

    int row = 0;
    int column = 0;
    int nextColumnDecl = 0;
    QHash<int, QString> columnDefaultStyles;
    int rowRepeat = 1;
    QString rowDefaultStyle;
    QHash<double, int> columnWidthVotes;

    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isEndElement() && xml.name() == u"table") {
            break;
        }
        if (xml.isEndElement() && xml.name() == u"table-row") {
            row += rowRepeat;
            continue;
        }
        if (!xml.isStartElement()) {
            continue;
        }
        const QStringView e = xml.name();
        if (e == u"table-column") {
            const int repeat = hasAttribute(xml, u"number-columns-repeated") ? attribute(xml, u"number-columns-repeated").toInt() : 1;
            const QString style = attribute(xml, u"style-name");
            const bool collapsed = attribute(xml, u"visibility") == u"collapse";
            const QString defaultCell = attribute(xml, u"default-cell-style-name");
            const auto width = m_columnWidths.constFind(style);
            if (width != m_columnWidths.constEnd()) {
                columnWidthVotes[width.value()] += std::min(repeat, LargeRepeat);
            }
            if (repeat < LargeRepeat) {
                for (int c = nextColumnDecl; c < nextColumnDecl + repeat && c < SheetLimits::MaxColumns; ++c) {
                    if (width != m_columnWidths.constEnd()) {
                        sheet->setColumnWidth(c, width.value());
                    }
                    if (collapsed) {
                        sheet->setColumnHidden(c, true);
                    }
                    if (!defaultCell.isEmpty() && defaultCell != u"Default") {
                        columnDefaultStyles.insert(c, defaultCell);
                    }
                }
            }
            nextColumnDecl += repeat;
        } else if (e == u"table-row") {
            rowRepeat = hasAttribute(xml, u"number-rows-repeated") ? attribute(xml, u"number-rows-repeated").toInt() : 1;
            rowDefaultStyle = attribute(xml, u"default-cell-style-name");
            column = 0;
            const QString style = attribute(xml, u"style-name");
            const QString visibility = attribute(xml, u"visibility");
            const bool collapsed = visibility == u"collapse" || visibility == u"filter";
            if (rowRepeat < LargeRepeat) {
                const auto height = m_rowHeights.constFind(style);
                const bool custom = !m_rowOptimal.value(style, true);
                for (int r = row; r < row + rowRepeat && r < SheetLimits::MaxRows; ++r) {
                    if (height != m_rowHeights.constEnd() && custom && std::fabs(height.value() - sheet->defaultRowHeight()) > 0.05) {
                        sheet->setRowHeight(r, height.value());
                    }
                    if (collapsed) {
                        sheet->setRowHidden(r, true);
                    }
                }
            }
        } else if (e == u"table-cell" || e == u"covered-table-cell") {
            const bool covered = e == u"covered-table-cell";
            const int repeat = hasAttribute(xml, u"number-columns-repeated") ? attribute(xml, u"number-columns-repeated").toInt() : 1;
            QString styleName = attribute(xml, u"style-name");
            if (styleName.isEmpty()) {
                styleName = !rowDefaultStyle.isEmpty() ? rowDefaultStyle : columnDefaultStyles.value(column);
            }
            const QString valueType = attribute(xml, u"value-type");
            const QString formulaAttr = attribute(xml, u"formula");
            const bool matrixFormula = hasAttribute(xml, u"number-matrix-columns-spanned") || hasAttribute(xml, u"number-matrix-rows-spanned");
            const int matrixColumns = std::max(1, attribute(xml, u"number-matrix-columns-spanned").toInt());
            const int matrixRows = std::max(1, attribute(xml, u"number-matrix-rows-spanned").toInt());
            const int colSpan = attribute(xml, u"number-columns-spanned").toInt();
            const int rowSpan = attribute(xml, u"number-rows-spanned").toInt();

            Cell cell;
            if (!formulaAttr.isEmpty()) {
                cell.formula = FormulaConverter::fromOpenFormula(formulaAttr);
            }
            if (valueType == u"float" || valueType == u"percentage" || valueType == u"currency") {
                cell.value = Value::number(attribute(xml, u"value").toDouble());
            } else if (valueType == u"boolean") {
                cell.value = Value::boolean(toBool(attribute(xml, u"boolean-value")));
            } else if (valueType == u"date") {
                // Parsed by hand: Qt's ISO parser stops at milliseconds.
                const QString dv = attribute(xml, u"date-value");
                const QDate date = QDate::fromString(dv.left(10), Qt::ISODate);
                if (date.isValid()) {
                    double seconds = 0;
                    static const QRegularExpression time(QStringLiteral(R"(T(\d{1,2}):(\d{2})(?::(\d{2}(?:\.\d+)?))?)"));
                    const QRegularExpressionMatch m = time.match(dv);
                    if (m.hasMatch()) {
                        seconds = m.captured(1).toDouble() * 3600 + m.captured(2).toDouble() * 60 + m.captured(3).toDouble();
                    }
                    cell.value = Value::number(Formula::dateToSerial(date, m_workbook->date1904()) + seconds / 86400.0);
                }
            } else if (valueType == u"time") {
                cell.value = Value::number(parseDuration(attribute(xml, u"time-value")));
            }
            const bool hasStringValue = hasAttribute(xml, u"string-value");
            const QString stringValue = attribute(xml, u"string-value");

            const QString text = readParagraphs(xml); // consumes the element
            if (text.size() > SheetLimits::MaxTextLength) {
                const QString note = i18n("Some cells contained more than %1 characters and were shortened.", SheetLimits::MaxTextLength);
                if (!m_result.warnings.contains(note)) {
                    m_result.warnings.append(note);
                }
            }
            if (valueType == u"string" || (valueType.isEmpty() && !text.isEmpty())) {
                cell.value = Value::text(hasStringValue ? stringValue : text);
                if (!cell.formula.isEmpty()) {
                    const Value::Error err = Value::errorFromString(text);
                    if (err != Value::Error::None) {
                        cell.value = Value::error(err);
                    }
                }
            }

            if (cell.hasFormula() && !cell.value.isEmpty()) {
                cell.fileValue = cell.value;
                cell.hasFileValue = true;
                cell.preferFileValue = matrixFormula;
                if (matrixFormula) {
                    cell.arrayRange = CellRange(row, column, row + matrixRows - 1, column + matrixColumns - 1);
                }
            }
            const bool hasContent = cell.hasContent();
            const int styleId = (styleName.isEmpty() || styleName == u"Default") ? 0 : styleIdFor(styleName);
            cell.styleId = styleId;
            // Apply styles to empty cells only within a sane area (whole-row/column styles are not supported).
            const bool apply = !covered && (hasContent || (styleId != 0 && repeat < LargeRepeat && rowRepeat < LargeRepeat));
            if (apply) {
                for (int r = row; r < row + std::min(rowRepeat, LargeRepeat) && r < SheetLimits::MaxRows; ++r) {
                    for (int c = column; c < column + repeat && c < SheetLimits::MaxColumns; ++c) {
                        sheet->setCell(r, c, cell);
                    }
                }
            }
            if (colSpan > 1 || rowSpan > 1) {
                sheet->addMerge(CellRange(row, column, row + std::max(rowSpan, 1) - 1, column + std::max(colSpan, 1) - 1), false);
            }
            column += repeat;
        } else if (e == u"shapes" || e == u"named-expressions" || e == u"database-ranges") {
            if (e == u"shapes") {
                const QString note = i18n("Charts, pictures and drawings are not supported yet and were not loaded.");
                if (!m_result.warnings.contains(note)) {
                    m_result.warnings.append(note);
                }
            }
            xml.skipCurrentElement();
        }
    }

    // The most common column width is the sheet's default.
    int bestVotes = 0;
    for (auto it = columnWidthVotes.cbegin(); it != columnWidthVotes.cend(); ++it) {
        if (it.value() > bestVotes) {
            bestVotes = it.value();
            sheet->setDefaultColumnWidth(it.key());
        }
    }
    const QList<int> customColumns = sheet->columnWidths().keys();
    for (int c : customColumns) {
        if (std::fabs(sheet->columnWidth(c) - sheet->defaultColumnWidth()) < 0.05) {
            sheet->resetColumnWidth(c);
        }
    }

    const QHash<QString, QString> settings = m_sheetSettings.value(sheet->name());
    if (settings.contains(QStringLiteral("ShowGrid"))) {
        sheet->setShowGridlines(settings.value(QStringLiteral("ShowGrid")) == u"true");
    }
    if (settings.contains(QStringLiteral("HasColumnRowHeaders"))) {
        sheet->setShowHeadings(settings.value(QStringLiteral("HasColumnRowHeaders")) == u"true");
    }
    // Freeze Panes: split mode 2 = frozen; positions count columns/rows.
    if (settings.value(QStringLiteral("HorizontalSplitMode")) == u"2" || settings.value(QStringLiteral("VerticalSplitMode")) == u"2") {
        const int columns =
            settings.value(QStringLiteral("HorizontalSplitMode")) == u"2" ? settings.value(QStringLiteral("HorizontalSplitPosition")).toInt() : 0;
        const int rows = settings.value(QStringLiteral("VerticalSplitMode")) == u"2" ? settings.value(QStringLiteral("VerticalSplitPosition")).toInt() : 0;
        sheet->setFrozen(rows, columns);
    }
    if (settings.contains(QStringLiteral("ZoomValue"))) {
        sheet->setZoom(std::clamp(settings.value(QStringLiteral("ZoomValue")).toInt(), 10, 400));
    }
    if (settings.contains(QStringLiteral("CursorPositionX"))) {
        sheet->setActiveCell(
            CellPosition(settings.value(QStringLiteral("CursorPositionY")).toInt(), settings.value(QStringLiteral("CursorPositionX")).toInt()));
    }
}

void OdsReader::readDatabaseRange(QXmlStreamReader &xml)
{
    // "Sheet1.A1:Sheet1.D10", "$'My Sheet'.$A$1:.$D$10"
    QString address = attribute(xml, u"target-range-address").remove(u'$');
    const bool buttons = attribute(xml, u"display-filter-buttons") == u"true";
    QString sheetName;
    if (address.startsWith(u'\'')) {
        int i = 1;
        for (; i < address.size(); ++i) {
            if (address.at(i) == u'\'') {
                if (i + 1 < address.size() && address.at(i + 1) == u'\'') {
                    sheetName += u'\'';
                    ++i;
                    continue;
                }
                break;
            }
            sheetName += address.at(i);
        }
        address = address.mid(i + 2);
    } else {
        const int dot = address.indexOf(u'.');
        sheetName = address.left(dot);
        address = address.mid(dot + 1);
    }
    const int colon = address.indexOf(u':');
    const int lastDot = address.lastIndexOf(u'.');
    const CellPosition first = CellPosition::fromString(colon < 0 ? address : address.left(colon));
    const CellPosition last = colon < 0 ? first : CellPosition::fromString(address.mid(std::max(lastDot, colon) + 1));
    Sheet *sheet = m_workbook->sheetByName(sheetName);

    // The filter: one condition, or conditions joined by And, where a column's alternatives sit in an Or.
    struct Condition {
        int field = 0;
        QString op;
        QString value;
        QStringList items;
        bool hasItems = false;
        int orGroup = -1;
    };
    QList<Condition> conditions;
    bool unsupported = false;
    bool topLevelOr = false;
    int depth = 0;
    int orGroup = -1;
    int orGroups = 0;
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isEndElement()) {
            if (xml.name() == u"database-range") {
                break;
            }
            if (xml.name() == u"filter-or") {
                orGroup = -1;
                --depth;
            } else if (xml.name() == u"filter-and") {
                --depth;
            }
            continue;
        }
        if (!xml.isStartElement()) {
            continue;
        }
        const QStringView e = xml.name();
        if (e == u"filter-and") {
            ++depth;
        } else if (e == u"filter-or") {
            topLevelOr |= depth == 0;
            orGroup = orGroups++;
            ++depth;
        } else if (e == u"filter-condition") {
            Condition c;
            c.field = attribute(xml, u"field-number").toInt();
            c.op = attribute(xml, u"operator");
            c.value = attribute(xml, u"value");
            c.orGroup = orGroup;
            conditions.append(c);
        } else if (e == u"filter-set-item" && !conditions.isEmpty()) {
            conditions.last().hasItems = true;
            conditions.last().items.append(attribute(xml, u"value"));
        }
    }
    if (!sheet || !first.isValid() || !last.isValid() || !buttons || sheet->autoFilter().isValid()) {
        return; // a plain database range, not an AutoFilter
    }
    AutoFilter filter;
    filter.range = CellRange(first.row, first.column, last.row, last.column);

    QHash<int, int> fieldOfGroup;
    for (const Condition &c : std::as_const(conditions)) {
        if (c.field < 0 || c.field >= filter.range.columnCount()) {
            unsupported = true;
            continue;
        }
        // An Or across different columns can't be shown as column filters.
        if (c.orGroup >= 0) {
            if (fieldOfGroup.value(c.orGroup, c.field) != c.field) {
                unsupported = true;
                continue;
            }
            fieldOfGroup.insert(c.orGroup, c.field);
        }
        if (c.hasItems) {
            FilterColumn column;
            for (const QString &item : c.items) {
                if (item.isEmpty()) {
                    column.blanks = true;
                } else {
                    column.values.append(item);
                }
            }
            filter.columns.insert(c.field, column);
            continue;
        }
        FilterCriterion criterion;
        const bool negated = c.op.startsWith(u'!');
        const QString op = negated && c.op != u"!=" ? c.op.mid(1) : c.op;
        using Op = FilterCriterion::Operator;
        if (op == u"=" || op == u"!=") {
            criterion.op = op == u"=" ? Op::Equal : Op::NotEqual;
            criterion.value = c.value;
        } else if (op == u">" || op == u">=" || op == u"<" || op == u"<=") {
            criterion.op = op == u">" ? Op::GreaterThan : op == u">=" ? Op::GreaterThanOrEqual : op == u"<" ? Op::LessThan : Op::LessThanOrEqual;
            criterion.value = c.value;
        } else if (op == u"empty" || op == u"begins" || op == u"ends" || op == u"contains") {
            criterion.op = negated ? Op::NotEqual : Op::Equal;
            criterion.value = op == u"empty" ? QString()
                : op == u"begins"            ? QString(c.value + u'*')
                : op == u"ends"              ? QString(u'*' + c.value)
                                             : QString(u'*' + c.value + u'*');
        } else {
            unsupported = true; // regular expressions, top and bottom values, colors
            continue;
        }
        FilterColumn &column = filter.columns[c.field];
        if (column.type != FilterColumn::Type::Custom) {
            column = FilterColumn();
            column.type = FilterColumn::Type::Custom;
            column.matchAll = c.orGroup < 0;
        }
        if (column.criteria.size() < 2) {
            column.criteria.append(criterion);
        } else {
            unsupported = true;
        }
    }
    if (topLevelOr && fieldOfGroup.size() != 1) {
        unsupported = true;
    }
    if (unsupported) {
        m_result.warnings.append(i18n("Some filters of the sheet \"%1\" are not supported yet. The rows they hide stay hidden.", sheet->name()));
    }
    sheet->setAutoFilter(filter);
}

void OdsReader::readContent()
{
    QXmlStreamReader xml(readPart(QStringLiteral("content.xml")));
    while (!xml.atEnd()) {
        xml.readNext();
        if (!xml.isStartElement()) {
            continue;
        }
        const QStringView e = xml.name();
        if (e == u"font-face") {
            m_fontFaces.insert(attribute(xml, u"name"), attribute(xml, u"font-family").remove(u'\''));
        } else if (e == u"automatic-styles") {
            readStyles(xml, true);
        } else if (e == u"null-date") {
            const QString date = attribute(xml, u"date-value");
            m_workbook->setDate1904(date.startsWith(QLatin1String("1904")));
        } else if (e == u"table") {
            readTable(xml);
        } else if (e == u"database-range") {
            readDatabaseRange(xml);
        }
    }
    if (xml.hasError()) {
        m_result.warnings.append(i18n("The document content is damaged: %1", xml.errorString()));
    }
}

void OdsReader::readMeta()
{
    QXmlStreamReader xml(readPart(QStringLiteral("meta.xml")));
    DocumentProperties &props = m_workbook->properties();
    while (!xml.atEnd()) {
        xml.readNext();
        if (!xml.isStartElement()) {
            continue;
        }
        const QStringView e = xml.name();
        if (e == u"title") {
            props.title = xml.readElementText();
        } else if (e == u"subject") {
            props.subject = xml.readElementText();
        } else if (e == u"initial-creator") {
            props.creator = xml.readElementText();
        } else if (e == u"creator") {
            props.lastModifiedBy = xml.readElementText();
        } else if (e == u"description") {
            props.description = xml.readElementText();
        } else if (e == u"keyword") {
            props.keywords += (props.keywords.isEmpty() ? QString() : QStringLiteral(", ")) + xml.readElementText();
        } else if (e == u"creation-date") {
            props.created = QDateTime::fromString(xml.readElementText(), Qt::ISODate);
        } else if (e == u"date") {
            props.modified = QDateTime::fromString(xml.readElementText(), Qt::ISODate);
        }
    }
}

void OdsReader::readSettings()
{
    // ooo:view-settings › Views › view1 › Tables › <sheet> › config-items
    QXmlStreamReader xml(readPart(QStringLiteral("settings.xml")));
    QStringList path;
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement()) {
            const QStringView e = xml.name();
            if (e == u"config-item-map-named" || e == u"config-item-map-entry" || e == u"config-item-map-indexed" || e == u"config-item-set") {
                path.append(attribute(xml, u"name"));
            } else if (e == u"config-item") {
                const QString name = attribute(xml, u"name");
                const QString value = xml.readElementText();
                const qsizetype tables = path.indexOf(QStringLiteral("Tables"));
                if (tables >= 0 && tables + 1 < path.size()) {
                    m_sheetSettings[path[tables + 1]].insert(name, value);
                } else if (name == u"ShowGrid" || name == u"HasColumnRowHeaders") {
                    // View-wide defaults apply to sheets without their own entry.
                    m_sheetSettings[QString()].insert(name, value);
                }
            }
        } else if (xml.isEndElement()) {
            const QStringView e = xml.name();
            if (e == u"config-item-map-named" || e == u"config-item-map-entry" || e == u"config-item-map-indexed" || e == u"config-item-set") {
                if (!path.isEmpty()) {
                    path.removeLast();
                }
            }
        }
    }
    // Merge view-wide defaults.
    const QHash<QString, QString> defaults = m_sheetSettings.value(QString());
    for (auto it = m_sheetSettings.begin(); it != m_sheetSettings.end(); ++it) {
        for (auto d = defaults.cbegin(); d != defaults.cend(); ++d) {
            if (!it.value().contains(d.key())) {
                it.value().insert(d.key(), d.value());
            }
        }
    }
}

DocumentIO::Result OdsReader::read(QIODevice *device, Workbook *workbook)
{
    m_workbook = workbook;
    m_result = DocumentIO::Result();

    if (!m_package.open(device)) {
        m_result.errorMessage = DocumentIO::packageErrorMessage(int(m_package.error()), DocumentIO::Format::Ods);
        return m_result;
    }
    // Encrypted ODF: the manifest lists encryption data for the parts.
    if (m_package.read(QStringLiteral("META-INF/manifest.xml")).contains("encryption-data")) {
        m_result.errorMessage = DocumentIO::packageErrorMessage(int(Package::Error::Encrypted), DocumentIO::Format::Ods);
        return m_result;
    }
    if (!m_package.contains(QStringLiteral("content.xml"))) {
        m_result.errorMessage = i18n("The file does not contain any spreadsheet content.");
        return m_result;
    }
    const QByteArray mimetype = m_package.read(QStringLiteral("mimetype"));
    if (mimetype.startsWith("application/vnd.sun.xml")) {
        m_result.errorMessage = i18n("This is an OpenOffice.org 1.x document (.sxc), an older format that Kolumn cannot open.");
        return m_result;
    }
    if (!mimetype.isEmpty() && !QString::fromLatin1(mimetype).startsWith(QLatin1String("application/vnd.oasis.opendocument.spreadsheet"))) {
        m_result.errorMessage = i18n("The file is an OpenDocument file, but not a spreadsheet.");
        return m_result;
    }

    // Common styles and the default cell style.
    {
        QXmlStreamReader xml(readPart(QStringLiteral("styles.xml")));
        while (!xml.atEnd()) {
            xml.readNext();
            if (!xml.isStartElement()) {
                continue;
            }
            if (xml.name() == u"font-face") {
                m_fontFaces.insert(attribute(xml, u"name"), attribute(xml, u"font-family").remove(u'\''));
            } else if (xml.name() == u"styles" || xml.name() == u"automatic-styles") {
                readStyles(xml, xml.name() == u"automatic-styles");
            }
        }
    }
    // Default font: from the default cell style, else the "Default" common style.
    {
        Properties defaults = m_cellStyles.value(QString());
        const Properties named = m_cellStyles.value(QStringLiteral("Default"));
        for (auto it = named.cbegin(); it != named.cend(); ++it) {
            defaults.insert(it.key(), it.value());
        }
        QString family = m_fontFaces.value(defaults.value(QStringLiteral("font-name")), defaults.value(QStringLiteral("font-name")));
        if (family.isEmpty()) {
            family = defaults.value(QStringLiteral("font-family")).remove(u'\'');
        }
        workbook->setDefaultFontFamily(family.isEmpty() ? QStringLiteral("Liberation Sans") : family);
        const double size = lengthToPoints(defaults.value(QStringLiteral("font-size")));
        workbook->setDefaultFontSize(size > 0 ? size : 10.0);
    }

    readSettings();
    readContent();
    readMeta();

    if (workbook->sheetCount() == 0) {
        workbook->appendSheet(workbook->uniqueSheetName());
    }
    workbook->recalculate();
    if (m_package.refusedPart()) {
        m_result.warnings.append(i18n("Parts of the file were not loaded because they were unusually large or used unsupported XML features."));
    }
    m_result.success = true;
    qCDebug(KOLUMN_CORE_LOG) << "Loaded ods with" << workbook->sheetCount() << "sheets," << workbook->formats().size() << "styles";
    return m_result;
}
