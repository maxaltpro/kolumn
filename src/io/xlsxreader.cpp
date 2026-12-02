/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "xlsxreader.h"

#include "core/formula/evaluator.h"
#include "core/formula/tokenizer.h"
#include "core/numberformat.h"
#include "core/workbook.h"
#include "formulaconverter.h"
#include "kolumn_core_debug.h"
#include "xmlhelpers.h"

#include <KLocalizedString>

#include <QDateTime>
#include <QXmlStreamReader>

#include <cmath>

using namespace XmlHelpers;

namespace
{

// Microsoft Excel's maximum digit width for the default font (Calibri/Aptos 11) at 96 DPI.
constexpr double MaxDigitWidth = 7.0;

const QRgb s_indexedPalette[] = {
    0x000000, 0xFFFFFF, 0xFF0000, 0x00FF00, 0x0000FF, 0xFFFF00, 0xFF00FF, 0x00FFFF, 0x000000, 0xFFFFFF, 0xFF0000, 0x00FF00, 0x0000FF,
    0xFFFF00, 0xFF00FF, 0x00FFFF, 0x800000, 0x008000, 0x000080, 0x808000, 0x800080, 0x008080, 0xC0C0C0, 0x808080, 0x9999FF, 0x993366,
    0xFFFFCC, 0xCCFFFF, 0x660066, 0xFF8080, 0x0066CC, 0xCCCCFF, 0x000080, 0xFF00FF, 0xFFFF00, 0x00FFFF, 0x800080, 0x800000, 0x008080,
    0x0000FF, 0x00CCFF, 0xCCFFFF, 0xCCFFCC, 0xFFFF99, 0x99CCFF, 0xFF99CC, 0xCC99FF, 0xFFCC99, 0x3366FF, 0x33CCCC, 0x99CC00, 0xFFCC00,
    0xFF9900, 0xFF6600, 0x666699, 0x969696, 0x003366, 0x339966, 0x003300, 0x333300, 0x993300, 0x993366, 0x333399, 0x333333,
};

QColor applyTint(const QColor &color, double tint)
{
    if (tint == 0.0 || !color.isValid()) {
        return color;
    }
    float h;
    float s;
    float l;
    float a;
    color.getHslF(&h, &s, &l, &a);
    if (tint < 0) {
        l = l * float(1.0 + tint);
    } else {
        l = l * float(1.0 - tint) + float(tint);
    }
    return QColor::fromHslF(h, s, std::clamp(l, 0.0f, 1.0f), a);
}

CellBorder::Style borderStyle(const QString &style)
{
    if (style == u"thin") {
        return CellBorder::Style::Thin;
    }
    if (style == u"medium" || style == u"mediumDashDot" || style == u"mediumDashDotDot" || style == u"slantDashDot") {
        return style == u"medium" ? CellBorder::Style::Medium : CellBorder::Style::Dashed;
    }
    if (style == u"thick") {
        return CellBorder::Style::Thick;
    }
    if (style == u"dashed" || style == u"mediumDashed" || style == u"dashDot" || style == u"dashDotDot") {
        return CellBorder::Style::Dashed;
    }
    if (style == u"dotted") {
        return CellBorder::Style::Dotted;
    }
    if (style == u"double") {
        return CellBorder::Style::Double;
    }
    if (style == u"hair") {
        return CellBorder::Style::Hair;
    }
    return CellBorder::Style::None;
}

CellFormat::HorizontalAlignment horizontalAlignment(const QString &value)
{
    if (value == u"left") {
        return CellFormat::HorizontalAlignment::Left;
    }
    if (value == u"center") {
        return CellFormat::HorizontalAlignment::Center;
    }
    if (value == u"right") {
        return CellFormat::HorizontalAlignment::Right;
    }
    if (value == u"fill") {
        return CellFormat::HorizontalAlignment::Fill;
    }
    if (value == u"justify" || value == u"distributed") {
        return CellFormat::HorizontalAlignment::Justify;
    }
    if (value == u"centerContinuous") {
        return CellFormat::HorizontalAlignment::CenterAcrossSelection;
    }
    return CellFormat::HorizontalAlignment::General;
}

CellFormat::VerticalAlignment verticalAlignment(const QString &value)
{
    if (value == u"top") {
        return CellFormat::VerticalAlignment::Top;
    }
    if (value == u"center") {
        return CellFormat::VerticalAlignment::Center;
    }
    if (value == u"justify" || value == u"distributed") {
        return CellFormat::VerticalAlignment::Justify;
    }
    return CellFormat::VerticalAlignment::Bottom;
}

} // namespace

double XlsxReader::columnWidthToPoints(double characters)
{
    // ECMA-376 Part 1, §18.3.1.13: pixels = Truncate(((256 * width + Truncate(128 / MDW)) / 256) * MDW)
    const double pixels = std::trunc(((256.0 * characters + std::trunc(128.0 / MaxDigitWidth)) / 256.0) * MaxDigitWidth);
    return pixels * 0.75;
}

double XlsxReader::pointsToColumnWidth(double points)
{
    // Inverse of columnWidthToPoints(), rounded to 1/256 character like Microsoft Excel stores it.
    const double pixels = std::round(points / 0.75);
    return std::round(pixels / MaxDigitWidth * 256.0) / 256.0;
}

QByteArray XlsxReader::readPart(const QString &path) const
{
    return m_package.read(path);
}

QString XlsxReader::resolveTarget(const QString &basePart, const QString &target)
{
    if (target.startsWith(u'/')) {
        return target.mid(1);
    }
    QString dir = basePart.left(basePart.lastIndexOf(u'/') + 1);
    QStringList segments = QString(dir + target).split(u'/', Qt::SkipEmptyParts);
    QStringList resolved;
    for (const QString &s : std::as_const(segments)) {
        if (s == u"..") {
            if (!resolved.isEmpty()) {
                resolved.removeLast();
            }
        } else if (s != u".") {
            resolved.append(s);
        }
    }
    return resolved.join(u'/');
}

QMap<QString, QString> XlsxReader::readRelationships(const QString &partPath) const
{
    const qsizetype slash = partPath.lastIndexOf(u'/');
    const QString relsPath = partPath.left(slash + 1) + QStringLiteral("_rels/") + partPath.mid(slash + 1) + QStringLiteral(".rels");
    QMap<QString, QString> rels;
    QXmlStreamReader xml(readPart(relsPath));
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement() && xml.name() == u"Relationship" && attribute(xml, u"TargetMode") != u"External") {
            rels.insert(attribute(xml, u"Id"), resolveTarget(partPath, attribute(xml, u"Target")));
        }
    }
    return rels;
}

QColor XlsxReader::readColor(QXmlStreamReader &xml) const
{
    QColor color;
    if (hasAttribute(xml, u"rgb")) {
        color = argbColor(attribute(xml, u"rgb"));
    } else if (hasAttribute(xml, u"theme")) {
        const int index = attribute(xml, u"theme").toInt();
        color = m_themeColors.value(index);
    } else if (hasAttribute(xml, u"indexed")) {
        const int index = attribute(xml, u"indexed").toInt();
        if (index < m_indexedColors.size()) {
            color = m_indexedColors[index];
        }
        // 64 = system foreground, 65 = system background → automatic
    }
    // auto="1" means automatic colour → leave invalid
    if (hasAttribute(xml, u"tint")) {
        color = applyTint(color, attribute(xml, u"tint").toDouble());
    }
    return color;
}

void XlsxReader::readTheme(const QString &path)
{
    // SpreadsheetML theme indices: 0 lt1, 1 dk1, 2 lt2, 3 dk2, 4–9 accent1–6, 10 hlink, 11 folHlink
    QHash<QString, QColor> scheme;
    QXmlStreamReader xml(readPart(path));
    QString current;
    bool inScheme = false;
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement()) {
            if (xml.name() == u"clrScheme") {
                inScheme = true;
            } else if (inScheme && current.isEmpty()) {
                current = xml.name().toString();
            } else if (inScheme && xml.name() == u"srgbClr") {
                scheme.insert(current, argbColor(attribute(xml, u"val")));
            } else if (inScheme && xml.name() == u"sysClr") {
                scheme.insert(current, argbColor(attribute(xml, u"lastClr")));
            }
        } else if (xml.isEndElement()) {
            if (xml.name() == u"clrScheme") {
                break;
            }
            if (xml.name() == current) {
                current.clear();
            }
        }
    }
    const char *order[] = {"lt1", "dk1", "lt2", "dk2", "accent1", "accent2", "accent3", "accent4", "accent5", "accent6", "hlink", "folHlink"};
    m_themeColors.clear();
    for (const char *name : order) {
        m_themeColors.append(scheme.value(QString::fromLatin1(name)));
    }
}

void XlsxReader::readStyles(const QString &path)
{
    QXmlStreamReader xml(readPart(path));
    enum class Section {
        None,
        Fonts,
        Fills,
        Borders,
        CellXfs,
        CellStyleXfs,
        Colors,
    } section = Section::None;

    FontRecord font;
    QColor fill;
    QString patternType;
    std::array<CellBorder, 4> border;
    int borderSide = -1;
    CellFormat xf;
    bool inXf = false;
    bool customIndexed = false;

    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement()) {
            const QStringView name = xml.name();
            if (name == u"numFmt") {
                m_numberFormats.insert(attribute(xml, u"numFmtId").toInt(), attribute(xml, u"formatCode"));
            } else if (name == u"fonts") {
                section = Section::Fonts;
            } else if (name == u"fills") {
                section = Section::Fills;
            } else if (name == u"borders") {
                section = Section::Borders;
            } else if (name == u"cellXfs") {
                section = Section::CellXfs;
            } else if (name == u"cellStyleXfs") {
                section = Section::CellStyleXfs;
            } else if (name == u"indexedColors") {
                section = Section::Colors;
                customIndexed = true;
                m_indexedColors.clear();
            } else if (section == Section::Colors && name == u"rgbColor") {
                m_indexedColors.append(argbColor(attribute(xml, u"rgb")));
            } else if (section == Section::Fonts) {
                if (name == u"font") {
                    font = FontRecord();
                } else if (name == u"b") {
                    font.bold = toBool(attribute(xml, u"val"), true);
                } else if (name == u"i") {
                    font.italic = toBool(attribute(xml, u"val"), true);
                } else if (name == u"strike") {
                    font.strike = toBool(attribute(xml, u"val"), true);
                } else if (name == u"u") {
                    const QString v = attribute(xml, u"val");
                    font.underline = (v == u"double" || v == u"doubleAccounting") ? CellFormat::Underline::Double
                        : v == u"none"                                            ? CellFormat::Underline::None
                                                                                  : CellFormat::Underline::Single;
                } else if (name == u"sz") {
                    font.size = attribute(xml, u"val").toDouble();
                } else if (name == u"name" || name == u"rFont") {
                    font.name = attribute(xml, u"val");
                } else if (name == u"color") {
                    font.color = readColor(xml);
                }
            } else if (section == Section::Fills) {
                if (name == u"fill") {
                    fill = QColor();
                    patternType.clear();
                } else if (name == u"patternFill") {
                    patternType = attribute(xml, u"patternType");
                } else if (name == u"fgColor" && patternType != u"none") {
                    fill = readColor(xml);
                } else if (name == u"bgColor" && !fill.isValid() && patternType != u"none" && patternType != u"solid") {
                    fill = readColor(xml);
                } else if (name == u"stop" || name == u"gradientFill") {
                    // Gradient fills: approximate with the first stop colour.
                } else if (name == u"color" && !fill.isValid()) {
                    fill = readColor(xml);
                }
            } else if (section == Section::Borders) {
                if (name == u"border") {
                    border = {};
                    borderSide = -1;
                } else if (name == u"left" || name == u"start") {
                    borderSide = 0;
                } else if (name == u"right" || name == u"end") {
                    borderSide = 1;
                } else if (name == u"top") {
                    borderSide = 2;
                } else if (name == u"bottom") {
                    borderSide = 3;
                } else if (name == u"diagonal") {
                    borderSide = -1;
                } else if (name == u"color" && borderSide >= 0) {
                    border[borderSide].color = readColor(xml);
                }
                if (borderSide >= 0 && (name == u"left" || name == u"start" || name == u"right" || name == u"end" || name == u"top" || name == u"bottom")) {
                    border[borderSide].style = borderStyle(attribute(xml, u"style"));
                }
            } else if (section == Section::CellXfs) {
                if (name == u"xf") {
                    inXf = true;
                    xf = CellFormat();
                    const int numFmtId = attribute(xml, u"numFmtId").toInt();
                    QString code = m_numberFormats.value(numFmtId);
                    if (code.isEmpty()) {
                        code = numFmtId == 14 ? NumberFormat::shortDateCode(QLocale()) : NumberFormat::builtinCode(numFmtId);
                    }
                    xf.numberFormat = code.isEmpty() ? QStringLiteral("General") : code;
                    const FontRecord f = m_fonts.value(attribute(xml, u"fontId").toInt());
                    const FontRecord &defaultFont = m_fonts.isEmpty() ? f : m_fonts.first();
                    xf.fontFamily = f.name == defaultFont.name ? QString() : f.name;
                    xf.fontSize = f.size == defaultFont.size ? 0.0 : f.size;
                    xf.bold = f.bold;
                    xf.italic = f.italic;
                    xf.strikeOut = f.strike;
                    xf.underline = f.underline;
                    xf.textColor = f.color;
                    // Theme text colour dk1 (black) is the automatic colour in practice.
                    if (xf.textColor == m_themeColors.value(1) && xf.textColor == QColor(Qt::black)) {
                        xf.textColor = QColor();
                    }
                    xf.fillColor = m_fills.value(attribute(xml, u"fillId").toInt());
                    const auto b = m_borders.value(attribute(xml, u"borderId").toInt());
                    xf.leftBorder = b[0];
                    xf.rightBorder = b[1];
                    xf.topBorder = b[2];
                    xf.bottomBorder = b[3];
                } else if (inXf && name == u"alignment") {
                    xf.horizontalAlignment = horizontalAlignment(attribute(xml, u"horizontal"));
                    xf.verticalAlignment = verticalAlignment(attribute(xml, u"vertical"));
                    xf.wrapText = toBool(attribute(xml, u"wrapText"));
                    xf.shrinkToFit = toBool(attribute(xml, u"shrinkToFit"));
                    xf.indent = attribute(xml, u"indent").toInt();
                    const int rotation = attribute(xml, u"textRotation").toInt();
                    // OOXML: 0–90 counter-clockwise, 91–180 clockwise (= -1…-90), 255 vertical.
                    xf.rotation = rotation > 90 && rotation <= 180 ? 90 - rotation : rotation;
                } else if (inXf && name == u"protection") {
                    xf.locked = toBool(attribute(xml, u"locked"), true);
                    xf.hidden = toBool(attribute(xml, u"hidden"));
                }
            }
        } else if (xml.isEndElement()) {
            const QStringView name = xml.name();
            if (name == u"fonts" || name == u"fills" || name == u"borders" || name == u"cellXfs" || name == u"cellStyleXfs" || name == u"indexedColors") {
                section = Section::None;
            } else if (section == Section::Fonts && name == u"font") {
                m_fonts.append(font);
            } else if (section == Section::Fills && name == u"fill") {
                m_fills.append(fill);
            } else if (section == Section::Borders && name == u"border") {
                m_borders.append(border);
            } else if (section == Section::Borders && (name == u"left" || name == u"right" || name == u"top" || name == u"bottom")) {
                borderSide = -1;
            } else if (section == Section::CellXfs && name == u"xf") {
                inXf = false;
                m_xfStyles.append(m_workbook->internFormat(xf));
            }
        }
    }
    Q_UNUSED(customIndexed)
    if (!m_fonts.isEmpty()) {
        m_workbook->setDefaultFontFamily(m_fonts.first().name);
        if (m_fonts.first().size > 0) {
            m_workbook->setDefaultFontSize(m_fonts.first().size);
        }
    }
    if (xml.hasError()) {
        m_result.warnings.append(i18n("The style information is damaged; some formatting may be missing."));
    }
}

QString XlsxReader::readRichText(QXmlStreamReader &xml, const QString &endElement)
{
    // Concatenates <t> runs of <si>/<is>, skipping phonetic runs (<rPh>).
    QString text;
    int phoneticDepth = 0;
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement()) {
            if (xml.name() == u"rPh") {
                ++phoneticDepth;
            } else if (xml.name() == u"t" && phoneticDepth == 0) {
                text += xml.readElementText();
            }
        } else if (xml.isEndElement()) {
            if (xml.name() == u"rPh") {
                --phoneticDepth;
            } else if (xml.name() == endElement) {
                break;
            }
        }
    }
    return text;
}

void XlsxReader::readSharedStrings(const QString &path)
{
    QXmlStreamReader xml(readPart(path));
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement() && xml.name() == u"si") {
            const QString text = readRichText(xml, QStringLiteral("si"));
            if (text.size() > SheetLimits::MaxTextLength) {
                const QString note = i18n("Some cells contained more than %1 characters and were shortened.", SheetLimits::MaxTextLength);
                if (!m_result.warnings.contains(note)) {
                    m_result.warnings.append(note);
                }
            }
            m_sharedStrings.append(text.left(SheetLimits::MaxTextLength));
        }
    }
}

void XlsxReader::readCoreProperties()
{
    QXmlStreamReader xml(readPart(QStringLiteral("docProps/core.xml")));
    DocumentProperties &props = m_workbook->properties();
    while (!xml.atEnd()) {
        xml.readNext();
        if (!xml.isStartElement()) {
            continue;
        }
        const QStringView name = xml.name();
        if (name == u"title") {
            props.title = xml.readElementText();
        } else if (name == u"subject") {
            props.subject = xml.readElementText();
        } else if (name == u"creator") {
            props.creator = xml.readElementText();
        } else if (name == u"keywords") {
            props.keywords = xml.readElementText();
        } else if (name == u"description") {
            props.description = xml.readElementText();
        } else if (name == u"lastModifiedBy") {
            props.lastModifiedBy = xml.readElementText();
        } else if (name == u"created") {
            props.created = QDateTime::fromString(xml.readElementText(), Qt::ISODate);
        } else if (name == u"modified") {
            props.modified = QDateTime::fromString(xml.readElementText(), Qt::ISODate);
        }
    }
}

bool XlsxReader::readWorkbook(const QString &path, QList<SheetEntry> &sheets)
{
    const QMap<QString, QString> rels = readRelationships(path);
    QXmlStreamReader xml(readPart(path));
    while (!xml.atEnd()) {
        xml.readNext();
        if (!xml.isStartElement()) {
            continue;
        }
        if (xml.name() == u"workbookPr") {
            m_workbook->setDate1904(toBool(attribute(xml, u"date1904")));
        } else if (xml.name() == u"sheet") {
            SheetEntry entry;
            entry.name = attribute(xml, u"name");
            entry.path = rels.value(attribute(xml, u"id"));
            const QString state = attribute(xml, u"state");
            entry.hidden = state == u"hidden" || state == u"veryHidden";
            sheets.append(entry);
        } else if (xml.name() == u"definedName" && attribute(xml, u"name") != u"_xlnm._FilterDatabase") {
            if (!m_result.warnings.contains(i18n("Defined names are not supported yet and were ignored."))) {
                m_result.warnings.append(i18n("Defined names are not supported yet and were ignored."));
            }
        }
    }
    if (xml.hasError()) {
        m_result.errorMessage = i18n("The workbook part is damaged: %1", xml.errorString());
        return false;
    }
    return true;
}

void XlsxReader::readAutoFilter(QXmlStreamReader &xml, Sheet *sheet)
{
    AutoFilter filter;
    filter.range = CellRange::fromString(attribute(xml, u"ref"));
    int columnId = -1;
    bool unsupported = false;
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isEndElement() && xml.name() == u"autoFilter") {
            break;
        }
        if (!xml.isStartElement()) {
            continue;
        }
        const QStringView name = xml.name();
        if (name == u"filterColumn") {
            columnId = attribute(xml, u"colId").toInt();
        } else if (name == u"filters") {
            FilterColumn &column = filter.columns[columnId];
            column.type = FilterColumn::Type::Values;
            column.blanks = toBool(attribute(xml, u"blank"));
        } else if (name == u"filter") {
            filter.columns[columnId].values.append(attribute(xml, u"val"));
        } else if (name == u"dateGroupItem") {
            FilterDateGroup group;
            group.year = attribute(xml, u"year").toInt();
            group.month = hasAttribute(xml, u"month") ? attribute(xml, u"month").toInt() : 1;
            group.day = hasAttribute(xml, u"day") ? attribute(xml, u"day").toInt() : 1;
            const QString grouping = attribute(xml, u"dateTimeGrouping");
            // Times of day are grouped by their day.
            group.grouping = grouping == u"year" ? FilterDateGroup::Grouping::Year
                : grouping == u"month"           ? FilterDateGroup::Grouping::Month
                                                 : FilterDateGroup::Grouping::Day;
            filter.columns[columnId].dateGroups.append(group);
        } else if (name == u"customFilters") {
            FilterColumn &column = filter.columns[columnId];
            column.type = FilterColumn::Type::Custom;
            column.matchAll = toBool(attribute(xml, u"and"));
        } else if (name == u"customFilter") {
            FilterCriterion criterion;
            const QString op = attribute(xml, u"operator");
            criterion.op = op == u"notEqual"  ? FilterCriterion::Operator::NotEqual
                : op == u"greaterThan"        ? FilterCriterion::Operator::GreaterThan
                : op == u"greaterThanOrEqual" ? FilterCriterion::Operator::GreaterThanOrEqual
                : op == u"lessThan"           ? FilterCriterion::Operator::LessThan
                : op == u"lessThanOrEqual"    ? FilterCriterion::Operator::LessThanOrEqual
                                              : FilterCriterion::Operator::Equal;
            criterion.value = attribute(xml, u"val");
            if (criterion.value.trimmed().isEmpty()) {
                criterion.value.clear(); // a single space stands for blank cells
            }
            filter.columns[columnId].criteria.append(criterion);
        } else if (name == u"top10" || name == u"dynamicFilter" || name == u"colorFilter" || name == u"iconFilter") {
            unsupported = true;
        }
    }
    if (!filter.range.isValid()) {
        return;
    }
    // Columns without a filter Kolumn knows (or outside the range) carry no criteria.
    for (auto it = filter.columns.begin(); it != filter.columns.end();) {
        const FilterColumn &column = it.value();
        const bool empty =
            column.type == FilterColumn::Type::Custom ? column.criteria.isEmpty() : (column.values.isEmpty() && column.dateGroups.isEmpty() && !column.blanks);
        it = (empty || it.key() < 0 || it.key() >= filter.range.columnCount()) ? filter.columns.erase(it) : std::next(it);
    }
    if (unsupported) {
        m_result.warnings.append(i18n("Some filters (top 10, dynamic, color or icon filters) are not supported yet. The rows they hide stay hidden."));
    }
    sheet->setAutoFilter(filter);
}

void XlsxReader::readSheet(const QString &path, Sheet *sheet)
{
    QXmlStreamReader xml(readPart(path));

    struct SharedFormula {
        QString formula;
        int row;
        int column;
    };
    QHash<int, SharedFormula> sharedFormulas;

    int currentRow = -1;
    int nextColumn = 0;
    bool customDefaultHeight = false;

    while (!xml.atEnd()) {
        xml.readNext();
        if (!xml.isStartElement()) {
            continue;
        }
        const QStringView name = xml.name();
        if (name == u"tabColor") {
            sheet->setTabColor(readColor(xml));
        } else if (name == u"sheetView") {
            if (hasAttribute(xml, u"showGridLines")) {
                sheet->setShowGridlines(toBool(attribute(xml, u"showGridLines"), true));
            }
            if (hasAttribute(xml, u"showRowColHeaders")) {
                sheet->setShowHeadings(toBool(attribute(xml, u"showRowColHeaders"), true));
            }
            if (hasAttribute(xml, u"zoomScale")) {
                sheet->setZoom(std::clamp(attribute(xml, u"zoomScale").toInt(), 10, 400));
            }
        } else if (name == u"pane") {
            const QString state = attribute(xml, u"state");
            if (state == u"frozen" || state == u"frozenSplit") {
                sheet->setFrozen(int(attribute(xml, u"ySplit").toDouble()), int(attribute(xml, u"xSplit").toDouble()));
            }
        } else if (name == u"selection") {
            const CellPosition active = CellPosition::fromString(attribute(xml, u"activeCell"));
            if (active.isValid()) {
                sheet->setActiveCell(active);
            }
        } else if (name == u"sheetFormatPr") {
            if (hasAttribute(xml, u"defaultRowHeight")) {
                sheet->setDefaultRowHeight(attribute(xml, u"defaultRowHeight").toDouble());
                customDefaultHeight = true;
            }
            if (hasAttribute(xml, u"defaultColWidth")) {
                sheet->setDefaultColumnWidth(columnWidthToPoints(attribute(xml, u"defaultColWidth").toDouble()));
            } else if (hasAttribute(xml, u"baseColWidth")) {
                // Default width = baseColWidth + padding (5 px) in characters.
                const double base = attribute(xml, u"baseColWidth").toDouble();
                sheet->setDefaultColumnWidth((std::trunc(base * MaxDigitWidth + 5.0)) * 0.75);
            }
        } else if (name == u"col") {
            const int min = attribute(xml, u"min").toInt() - 1;
            const int max = std::min(attribute(xml, u"max").toInt() - 1, SheetLimits::MaxColumns - 1);
            const bool hidden = toBool(attribute(xml, u"hidden"));
            const bool hasWidth = hasAttribute(xml, u"width");
            const double width = columnWidthToPoints(attribute(xml, u"width").toDouble());
            // Many files declare a <col> spanning to XFD just to set a style; only record real widths.
            if (max - min > 1024 && !hidden) {
                if (hasWidth && toBool(attribute(xml, u"customWidth"))) {
                    sheet->setDefaultColumnWidth(width);
                }
                continue;
            }
            for (int c = min; c <= max; ++c) {
                if (hasWidth) {
                    sheet->setColumnWidth(c, width);
                }
                if (hidden) {
                    sheet->setColumnHidden(c, true);
                }
            }
        } else if (name == u"row") {
            currentRow = hasAttribute(xml, u"r") ? attribute(xml, u"r").toInt() - 1 : currentRow + 1;
            nextColumn = 0;
            if (hasAttribute(xml, u"ht") && (toBool(attribute(xml, u"customHeight")) || !customDefaultHeight)) {
                const double height = attribute(xml, u"ht").toDouble();
                if (std::fabs(height - sheet->defaultRowHeight()) > 0.01) {
                    sheet->setRowHeight(currentRow, height);
                }
            }
            if (toBool(attribute(xml, u"hidden"))) {
                sheet->setRowHidden(currentRow, true);
            }
        } else if (name == u"c") {
            CellPosition pos = CellPosition::fromString(attribute(xml, u"r"));
            if (!pos.isValid()) {
                pos = CellPosition(currentRow, nextColumn);
            }
            nextColumn = pos.column + 1;
            const QString type = attribute(xml, u"t");
            const int xfIndex = attribute(xml, u"s").toInt();

            Cell cell;
            cell.styleId = m_xfStyles.value(xfIndex, 0);
            QString rawValue;
            QString inlineText;
            bool hasInline = false;
            bool arrayFormula = false;

            while (!xml.atEnd()) {
                xml.readNext();
                if (xml.isEndElement() && xml.name() == u"c") {
                    break;
                }
                if (!xml.isStartElement()) {
                    continue;
                }
                if (xml.name() == u"v") {
                    rawValue = xml.readElementText();
                } else if (xml.name() == u"f") {
                    const QString fType = attribute(xml, u"t");
                    const QString si = attribute(xml, u"si");
                    arrayFormula = fType == u"array";
                    if (arrayFormula) {
                        const CellRange ref = CellRange::fromString(attribute(xml, u"ref"));
                        cell.arrayRange = ref.isValid() ? ref : CellRange(pos);
                    }
                    const QString text = xml.readElementText();
                    if (fType == u"shared" && !si.isEmpty()) {
                        if (!text.isEmpty()) {
                            sharedFormulas.insert(si.toInt(), {text, pos.row, pos.column});
                            cell.formula = FormulaConverter::fromOoxml(text);
                        } else if (sharedFormulas.contains(si.toInt())) {
                            const SharedFormula &master = sharedFormulas[si.toInt()];
                            cell.formula = FormulaConverter::fromOoxml(Formula::translate(master.formula, pos.row - master.row, pos.column - master.column));
                        }
                    } else if (!text.isEmpty()) {
                        cell.formula = FormulaConverter::fromOoxml(text);
                    }
                } else if (xml.name() == u"is") {
                    inlineText = readRichText(xml, QStringLiteral("is"));
                    hasInline = true;
                }
            }

            if (type == u"s") {
                const int index = rawValue.toInt();
                cell.value = Value::text(m_sharedStrings.value(index));
            } else if (type == u"inlineStr" || hasInline) {
                cell.value = Value::text(inlineText);
            } else if (type == u"str") {
                cell.value = Value::text(rawValue);
            } else if (type == u"b") {
                cell.value = Value::boolean(rawValue == u"1" || rawValue.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0);
            } else if (type == u"e") {
                cell.value = Value::error(Value::errorFromString(rawValue));
            } else if (type == u"d") {
                const QDateTime dt = QDateTime::fromString(rawValue, Qt::ISODate);
                if (dt.isValid()) {
                    cell.value = Value::number(Formula::dateToSerial(dt.date(), m_workbook->date1904()) + dt.time().msecsSinceStartOfDay() / 86400000.0);
                }
            } else if (!rawValue.isEmpty()) {
                bool ok = false;
                const double n = rawValue.toDouble(&ok);
                cell.value = ok ? Value::number(n) : Value::text(rawValue);
            }
            if (cell.hasFormula() && !cell.value.isEmpty()) {
                cell.fileValue = cell.value;
                cell.hasFileValue = true;
                cell.preferFileValue = arrayFormula;
            }
            if (!cell.isEmpty()) {
                sheet->setCell(pos.row, pos.column, cell);
            }
        } else if (name == u"mergeCell") {
            const CellRange range = CellRange::fromString(attribute(xml, u"ref"));
            if (range.isValid()) {
                sheet->addMerge(range, false);
            }
        } else if (name == u"customSheetViews") {
            xml.skipCurrentElement(); // saved views repeat panes, selections and filters; only the sheet's own count
        } else if (name == u"autoFilter") {
            readAutoFilter(xml, sheet);
        } else if (name == u"pageMargins") {
            PageSetup setup = sheet->pageSetup();
            setup.margins = QMarginsF(attribute(xml, u"left").toDouble(),
                                      attribute(xml, u"top").toDouble(),
                                      attribute(xml, u"right").toDouble(),
                                      attribute(xml, u"bottom").toDouble());
            sheet->setPageSetup(setup);
        } else if (name == u"printOptions") {
            PageSetup setup = sheet->pageSetup();
            setup.printGridlines = toBool(attribute(xml, u"gridLines"));
            setup.printHeadings = toBool(attribute(xml, u"headings"));
            sheet->setPageSetup(setup);
        } else if (name == u"pageSetup") {
            PageSetup setup = sheet->pageSetup();
            setup.orientation = attribute(xml, u"orientation") == u"landscape" ? QPageLayout::Landscape : QPageLayout::Portrait;
            const int paper = attribute(xml, u"paperSize").toInt();
            if (paper == 1) {
                setup.paperSize = QStringLiteral("Letter");
            } else if (paper == 5) {
                setup.paperSize = QStringLiteral("Legal");
            } else if (paper == 9) {
                setup.paperSize = QStringLiteral("A4");
            } else if (paper == 8) {
                setup.paperSize = QStringLiteral("A3");
            } else if (paper == 11) {
                setup.paperSize = QStringLiteral("A5");
            }
            if (hasAttribute(xml, u"scale")) {
                setup.scale = attribute(xml, u"scale").toInt();
            }
            sheet->setPageSetup(setup);
        } else if (name == u"drawing" || name == u"legacyDrawing") {
            const QString note = i18n("Charts, pictures and comments are not supported yet and were not loaded.");
            if (!m_result.warnings.contains(note)) {
                m_result.warnings.append(note);
            }
        } else if (name == u"conditionalFormatting" || name == u"dataValidations") {
            const QString note = i18n("Conditional formatting and data validation are not supported yet and were not loaded.");
            if (!m_result.warnings.contains(note)) {
                m_result.warnings.append(note);
            }
        }
    }
    if (xml.hasError()) {
        m_result.warnings.append(i18n("The sheet \"%1\" is damaged: %2", sheet->name(), xml.errorString()));
    }
}

DocumentIO::Result XlsxReader::read(QIODevice *device, Workbook *workbook)
{
    m_workbook = workbook;
    m_result = DocumentIO::Result();
    for (QRgb rgb : s_indexedPalette) {
        m_indexedColors.append(QColor::fromRgb(rgb));
    }

    if (!m_package.open(device)) {
        m_result.errorMessage = DocumentIO::packageErrorMessage(int(m_package.error()), DocumentIO::Format::Xlsx);
        return m_result;
    }

    // Locate the workbook part through the package relationships.
    QString workbookPath = QStringLiteral("xl/workbook.xml");
    {
        QXmlStreamReader xml(readPart(QStringLiteral("_rels/.rels")));
        while (!xml.atEnd()) {
            xml.readNext();
            if (xml.isStartElement() && xml.name() == u"Relationship" && attribute(xml, u"Type").endsWith(QLatin1String("/officeDocument"))) {
                workbookPath = resolveTarget(QString(), attribute(xml, u"Target"));
            }
        }
    }
    if (readPart(workbookPath).isEmpty()) {
        m_result.errorMessage = i18n("The file does not contain a workbook. It may be a different kind of Office document.");
        return m_result;
    }

    // Workbook-level parts, found by relationship type.
    {
        const qsizetype slash = workbookPath.lastIndexOf(u'/');
        const QString relsPath = workbookPath.left(slash + 1) + QStringLiteral("_rels/") + workbookPath.mid(slash + 1) + QStringLiteral(".rels");
        QXmlStreamReader xml(readPart(relsPath));
        QString stylesPath;
        QString sharedStringsPath;
        QString themePath;
        while (!xml.atEnd()) {
            xml.readNext();
            if (xml.isStartElement() && xml.name() == u"Relationship") {
                const QString type = attribute(xml, u"Type");
                const QString target = resolveTarget(workbookPath, attribute(xml, u"Target"));
                if (type.endsWith(QLatin1String("/styles"))) {
                    stylesPath = target;
                } else if (type.endsWith(QLatin1String("/sharedStrings"))) {
                    sharedStringsPath = target;
                } else if (type.endsWith(QLatin1String("/theme"))) {
                    themePath = target;
                }
            }
        }
        if (!themePath.isEmpty()) {
            readTheme(themePath);
        }
        if (!stylesPath.isEmpty()) {
            readStyles(stylesPath);
        }
        if (!sharedStringsPath.isEmpty()) {
            readSharedStrings(sharedStringsPath);
        }
    }
    if (workbook->defaultFontFamily().isEmpty()) {
        workbook->setDefaultFontFamily(QStringLiteral("Calibri"));
    }

    QList<SheetEntry> entries;
    if (!readWorkbook(workbookPath, entries)) {
        return m_result;
    }
    for (const SheetEntry &entry : std::as_const(entries)) {
        Sheet *sheet = workbook->appendSheet(entry.name);
        sheet->setHidden(entry.hidden);
        if (!entry.path.isEmpty()) {
            readSheet(entry.path, sheet);
        }
    }
    if (workbook->sheetCount() == 0) {
        workbook->appendSheet(workbook->uniqueSheetName());
    }
    readCoreProperties();
    workbook->recalculate();

    if (m_package.refusedPart()) {
        m_result.warnings.append(i18n("Parts of the file were not loaded because they were unusually large or used unsupported XML features."));
    }
    m_result.success = true;
    qCDebug(KOLUMN_CORE_LOG) << "Loaded xlsx with" << workbook->sheetCount() << "sheets," << workbook->formats().size() << "styles";
    return m_result;
}
