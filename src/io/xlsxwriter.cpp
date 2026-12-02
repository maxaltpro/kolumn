/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "xlsxwriter.h"

#include "core/numberformat.h"
#include "core/workbook.h"
#include "formulaconverter.h"
#include "kolumn_version.h"
#include "xlsxreader.h"

#include <KLocalizedString>
#include <KZip>

#include <QBuffer>
#include <QFont>
#include <QGuiApplication>
#include <QXmlStreamWriter>

#include <cmath>

namespace
{

const QString NsMain = QStringLiteral("http://schemas.openxmlformats.org/spreadsheetml/2006/main");
const QString NsRel = QStringLiteral("http://schemas.openxmlformats.org/officeDocument/2006/relationships");
const QString NsPackageRel = QStringLiteral("http://schemas.openxmlformats.org/package/2006/relationships");

QString argb(const QColor &c)
{
    return QStringLiteral("FF%1%2%3")
        .arg(c.red(), 2, 16, QLatin1Char('0'))
        .arg(c.green(), 2, 16, QLatin1Char('0'))
        .arg(c.blue(), 2, 16, QLatin1Char('0'))
        .toUpper();
}

QString number(double v)
{
    return QString::number(v, 'g', 17);
}

QString borderStyleName(CellBorder::Style style)
{
    switch (style) {
    case CellBorder::Style::None:
        return QString();
    case CellBorder::Style::Thin:
        return QStringLiteral("thin");
    case CellBorder::Style::Medium:
        return QStringLiteral("medium");
    case CellBorder::Style::Thick:
        return QStringLiteral("thick");
    case CellBorder::Style::Dashed:
        return QStringLiteral("dashed");
    case CellBorder::Style::Dotted:
        return QStringLiteral("dotted");
    case CellBorder::Style::Double:
        return QStringLiteral("double");
    case CellBorder::Style::Hair:
        return QStringLiteral("hair");
    }
    return QString();
}

QString horizontalName(CellFormat::HorizontalAlignment a)
{
    switch (a) {
    case CellFormat::HorizontalAlignment::General:
        return QString();
    case CellFormat::HorizontalAlignment::Left:
        return QStringLiteral("left");
    case CellFormat::HorizontalAlignment::Center:
        return QStringLiteral("center");
    case CellFormat::HorizontalAlignment::Right:
        return QStringLiteral("right");
    case CellFormat::HorizontalAlignment::Fill:
        return QStringLiteral("fill");
    case CellFormat::HorizontalAlignment::Justify:
        return QStringLiteral("justify");
    case CellFormat::HorizontalAlignment::CenterAcrossSelection:
        return QStringLiteral("centerContinuous");
    }
    return QString();
}

QString verticalName(CellFormat::VerticalAlignment a)
{
    switch (a) {
    case CellFormat::VerticalAlignment::Bottom:
        return QString();
    case CellFormat::VerticalAlignment::Center:
        return QStringLiteral("center");
    case CellFormat::VerticalAlignment::Top:
        return QStringLiteral("top");
    case CellFormat::VerticalAlignment::Justify:
        return QStringLiteral("justify");
    }
    return QString();
}

struct XmlDocument {
    QByteArray data;
    QBuffer buffer;
    QXmlStreamWriter xml;

    XmlDocument()
        : buffer(&data)
        , xml(&buffer)
    {
        buffer.open(QIODevice::WriteOnly);
        xml.writeStartDocument(QStringLiteral("1.0"), true);
    }

    QByteArray finish()
    {
        xml.writeEndDocument();
        buffer.close();
        return data;
    }
};

} // namespace

int XlsxWriter::sharedStringIndex(const QString &text)
{
    ++m_sharedStringCount;
    const auto it = m_sharedStringIndex.constFind(text);
    if (it != m_sharedStringIndex.constEnd()) {
        return it.value();
    }
    const int index = int(m_sharedStrings.size());
    m_sharedStrings.append(text);
    m_sharedStringIndex.insert(text, index);
    return index;
}

QByteArray XlsxWriter::contentTypes() const
{
    XmlDocument doc;
    QXmlStreamWriter &x = doc.xml;
    x.writeStartElement(QStringLiteral("Types"));
    x.writeDefaultNamespace(QStringLiteral("http://schemas.openxmlformats.org/package/2006/content-types"));
    x.writeEmptyElement(QStringLiteral("Default"));
    x.writeAttribute(QStringLiteral("Extension"), QStringLiteral("rels"));
    x.writeAttribute(QStringLiteral("ContentType"), QStringLiteral("application/vnd.openxmlformats-package.relationships+xml"));
    x.writeEmptyElement(QStringLiteral("Default"));
    x.writeAttribute(QStringLiteral("Extension"), QStringLiteral("xml"));
    x.writeAttribute(QStringLiteral("ContentType"), QStringLiteral("application/xml"));

    auto override = [&](const QString &part, const QString &type) {
        x.writeEmptyElement(QStringLiteral("Override"));
        x.writeAttribute(QStringLiteral("PartName"), part);
        x.writeAttribute(QStringLiteral("ContentType"), type);
    };
    override(QStringLiteral("/xl/workbook.xml"), QStringLiteral("application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml"));
    for (int i = 0; i < m_workbook->sheetCount(); ++i) {
        override(QStringLiteral("/xl/worksheets/sheet%1.xml").arg(i + 1),
                 QStringLiteral("application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml"));
    }
    override(QStringLiteral("/xl/styles.xml"), QStringLiteral("application/vnd.openxmlformats-officedocument.spreadsheetml.styles+xml"));
    override(QStringLiteral("/xl/sharedStrings.xml"), QStringLiteral("application/vnd.openxmlformats-officedocument.spreadsheetml.sharedStrings+xml"));
    override(QStringLiteral("/docProps/core.xml"), QStringLiteral("application/vnd.openxmlformats-package.core-properties+xml"));
    override(QStringLiteral("/docProps/app.xml"), QStringLiteral("application/vnd.openxmlformats-officedocument.extended-properties+xml"));
    x.writeEndElement();
    return doc.finish();
}

QByteArray XlsxWriter::rootRelationships() const
{
    XmlDocument doc;
    QXmlStreamWriter &x = doc.xml;
    x.writeStartElement(QStringLiteral("Relationships"));
    x.writeDefaultNamespace(NsPackageRel);
    auto rel = [&](const QString &id, const QString &type, const QString &target) {
        x.writeEmptyElement(QStringLiteral("Relationship"));
        x.writeAttribute(QStringLiteral("Id"), id);
        x.writeAttribute(QStringLiteral("Type"), type);
        x.writeAttribute(QStringLiteral("Target"), target);
    };
    rel(QStringLiteral("rId1"),
        QStringLiteral("http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument"),
        QStringLiteral("xl/workbook.xml"));
    rel(QStringLiteral("rId2"),
        QStringLiteral("http://schemas.openxmlformats.org/package/2006/relationships/metadata/core-properties"),
        QStringLiteral("docProps/core.xml"));
    rel(QStringLiteral("rId3"),
        QStringLiteral("http://schemas.openxmlformats.org/officeDocument/2006/relationships/extended-properties"),
        QStringLiteral("docProps/app.xml"));
    x.writeEndElement();
    return doc.finish();
}

QByteArray XlsxWriter::appProperties() const
{
    XmlDocument doc;
    QXmlStreamWriter &x = doc.xml;
    x.writeStartElement(QStringLiteral("Properties"));
    x.writeDefaultNamespace(QStringLiteral("http://schemas.openxmlformats.org/officeDocument/2006/extended-properties"));
    x.writeTextElement(QStringLiteral("Application"), QStringLiteral("Kolumn/") + QStringLiteral(KOLUMN_VERSION_STRING));
    x.writeTextElement(QStringLiteral("DocSecurity"), QStringLiteral("0"));
    x.writeTextElement(QStringLiteral("ScaleCrop"), QStringLiteral("false"));
    x.writeEndElement();
    return doc.finish();
}

QByteArray XlsxWriter::coreProperties() const
{
    const DocumentProperties &p = m_workbook->properties();
    XmlDocument doc;
    QXmlStreamWriter &x = doc.xml;
    x.writeNamespace(QStringLiteral("http://schemas.openxmlformats.org/package/2006/metadata/core-properties"), QStringLiteral("cp"));
    x.writeNamespace(QStringLiteral("http://purl.org/dc/elements/1.1/"), QStringLiteral("dc"));
    x.writeNamespace(QStringLiteral("http://purl.org/dc/terms/"), QStringLiteral("dcterms"));
    x.writeNamespace(QStringLiteral("http://www.w3.org/2001/XMLSchema-instance"), QStringLiteral("xsi"));
    const QString cp = QStringLiteral("http://schemas.openxmlformats.org/package/2006/metadata/core-properties");
    const QString dc = QStringLiteral("http://purl.org/dc/elements/1.1/");
    const QString dcterms = QStringLiteral("http://purl.org/dc/terms/");
    const QString xsi = QStringLiteral("http://www.w3.org/2001/XMLSchema-instance");
    x.writeStartElement(cp, QStringLiteral("coreProperties"));
    auto text = [&](const QString &ns, const QString &name, const QString &value) {
        if (!value.isEmpty()) {
            x.writeTextElement(ns, name, value);
        }
    };
    text(dc, QStringLiteral("title"), p.title);
    text(dc, QStringLiteral("subject"), p.subject);
    text(dc, QStringLiteral("creator"), p.creator);
    text(cp, QStringLiteral("keywords"), p.keywords);
    text(dc, QStringLiteral("description"), p.description);
    text(cp, QStringLiteral("lastModifiedBy"), p.lastModifiedBy);
    auto date = [&](const QString &name, const QDateTime &value) {
        if (!value.isValid()) {
            return;
        }
        x.writeStartElement(dcterms, name);
        x.writeAttribute(xsi, QStringLiteral("type"), QStringLiteral("dcterms:W3CDTF"));
        x.writeCharacters(value.toUTC().toString(Qt::ISODate));
        x.writeEndElement();
    };
    date(QStringLiteral("created"), p.created);
    date(QStringLiteral("modified"), p.modified);
    x.writeEndElement();
    return doc.finish();
}

QByteArray XlsxWriter::workbookPart() const
{
    XmlDocument doc;
    QXmlStreamWriter &x = doc.xml;
    x.writeStartElement(QStringLiteral("workbook"));
    x.writeDefaultNamespace(NsMain);
    x.writeNamespace(NsRel, QStringLiteral("r"));
    x.writeEmptyElement(QStringLiteral("workbookPr"));
    if (m_workbook->date1904()) {
        x.writeAttribute(QStringLiteral("date1904"), QStringLiteral("1"));
    }
    x.writeStartElement(QStringLiteral("bookViews"));
    x.writeEmptyElement(QStringLiteral("workbookView"));
    int firstVisible = 0;
    while (firstVisible < m_workbook->sheetCount() - 1 && m_workbook->sheet(firstVisible)->isHidden()) {
        ++firstVisible;
    }
    x.writeAttribute(QStringLiteral("firstSheet"), QString::number(firstVisible));
    x.writeAttribute(QStringLiteral("activeTab"), QString::number(firstVisible));
    x.writeEndElement(); // bookViews
    x.writeStartElement(QStringLiteral("sheets"));
    for (int i = 0; i < m_workbook->sheetCount(); ++i) {
        const Sheet *sheet = m_workbook->sheet(i);
        x.writeEmptyElement(QStringLiteral("sheet"));
        x.writeAttribute(QStringLiteral("name"), sheet->name());
        x.writeAttribute(QStringLiteral("sheetId"), QString::number(i + 1));
        if (sheet->isHidden()) {
            x.writeAttribute(QStringLiteral("state"), QStringLiteral("hidden"));
        }
        x.writeAttribute(NsRel, QStringLiteral("id"), QStringLiteral("rId%1").arg(i + 1));
    }
    x.writeEndElement(); // sheets
    // Microsoft Excel keeps each sheet's AutoFilter range as a hidden name as well.
    bool hasNames = false;
    for (int i = 0; i < m_workbook->sheetCount(); ++i) {
        const Sheet *sheet = m_workbook->sheet(i);
        const AutoFilter &filter = sheet->autoFilter();
        if (!filter.isValid()) {
            continue;
        }
        if (!hasNames) {
            x.writeStartElement(QStringLiteral("definedNames"));
            hasNames = true;
        }
        x.writeStartElement(QStringLiteral("definedName"));
        x.writeAttribute(QStringLiteral("name"), QStringLiteral("_xlnm._FilterDatabase"));
        x.writeAttribute(QStringLiteral("localSheetId"), QString::number(i));
        x.writeAttribute(QStringLiteral("hidden"), QStringLiteral("1"));
        const CellRange &r = filter.range;
        x.writeCharacters(QStringLiteral("%1!$%2$%3:$%4$%5")
                              .arg(CellReference::quoteSheetName(sheet->name()), CellReference::columnName(r.left))
                              .arg(r.top + 1)
                              .arg(CellReference::columnName(r.right))
                              .arg(r.bottom + 1));
        x.writeEndElement();
    }
    if (hasNames) {
        x.writeEndElement(); // definedNames
    }
    x.writeEmptyElement(QStringLiteral("calcPr"));
    x.writeAttribute(QStringLiteral("calcId"), QStringLiteral("191029"));
    x.writeAttribute(QStringLiteral("fullCalcOnLoad"), QStringLiteral("1"));
    x.writeEndElement(); // workbook
    return doc.finish();
}

QByteArray XlsxWriter::workbookRelationships() const
{
    XmlDocument doc;
    QXmlStreamWriter &x = doc.xml;
    x.writeStartElement(QStringLiteral("Relationships"));
    x.writeDefaultNamespace(NsPackageRel);
    auto rel = [&](const QString &id, const QString &type, const QString &target) {
        x.writeEmptyElement(QStringLiteral("Relationship"));
        x.writeAttribute(QStringLiteral("Id"), id);
        x.writeAttribute(QStringLiteral("Type"), NsRel + u'/' + type);
        x.writeAttribute(QStringLiteral("Target"), target);
    };
    const int n = m_workbook->sheetCount();
    for (int i = 0; i < n; ++i) {
        rel(QStringLiteral("rId%1").arg(i + 1), QStringLiteral("worksheet"), QStringLiteral("worksheets/sheet%1.xml").arg(i + 1));
    }
    rel(QStringLiteral("rId%1").arg(n + 1), QStringLiteral("styles"), QStringLiteral("styles.xml"));
    rel(QStringLiteral("rId%1").arg(n + 2), QStringLiteral("sharedStrings"), QStringLiteral("sharedStrings.xml"));
    x.writeEndElement();
    return doc.finish();
}

QByteArray XlsxWriter::stylesPart()
{
    // Collect the styles actually in use.
    QList<int> usedStyles = {0};
    {
        QSet<int> seen = {0};
        for (int i = 0; i < m_workbook->sheetCount(); ++i) {
            const Sheet *sheet = m_workbook->sheet(i);
            for (auto it = sheet->cells().cbegin(); it != sheet->cells().cend(); ++it) {
                if (!seen.contains(it.value().styleId)) {
                    seen.insert(it.value().styleId);
                    usedStyles.append(it.value().styleId);
                }
            }
        }
    }

    QString defaultFamily = m_workbook->defaultFontFamily();
    if (defaultFamily.isEmpty()) {
        defaultFamily = QGuiApplication::font().family();
    }
    const double defaultSize = m_workbook->defaultFontSize() > 0 ? m_workbook->defaultFontSize() : 11.0;

    struct FontKey {
        QString family;
        double size;
        bool bold, italic, strike;
        int underline;
        QRgb color;
        bool hasColor;
        bool operator==(const FontKey &o) const
        {
            return family == o.family && size == o.size && bold == o.bold && italic == o.italic && strike == o.strike && underline == o.underline
                && color == o.color && hasColor == o.hasColor;
        }
    };
    QList<FontKey> fonts = {{defaultFamily, defaultSize, false, false, false, 0, 0, false}};
    QList<QRgb> fills; // solid fill colours (index + 2)
    QList<std::array<CellBorder, 4>> borders = {{}};
    QHash<QString, int> customFormats;
    struct Xf {
        int numFmtId, fontId, fillId, borderId;
        const CellFormat *format;
    };
    QList<Xf> xfs;

    for (int styleId : std::as_const(usedStyles)) {
        const CellFormat &f = m_workbook->format(styleId);
        FontKey key{f.fontFamily.isEmpty() ? defaultFamily : f.fontFamily,
                    f.fontSize > 0 ? f.fontSize : defaultSize,
                    f.bold,
                    f.italic,
                    f.strikeOut,
                    int(f.underline),
                    f.textColor.isValid() ? f.textColor.rgb() : 0,
                    f.textColor.isValid()};
        int fontId = int(fonts.indexOf(key));
        if (fontId < 0) {
            fontId = int(fonts.size());
            fonts.append(key);
        }
        int fillId = 0;
        if (f.fillColor.isValid()) {
            qsizetype idx = fills.indexOf(f.fillColor.rgb());
            if (idx < 0) {
                idx = fills.size();
                fills.append(f.fillColor.rgb());
            }
            fillId = int(idx) + 2;
        }
        const std::array<CellBorder, 4> border = {f.leftBorder, f.rightBorder, f.topBorder, f.bottomBorder};
        int borderId = int(borders.indexOf(border));
        if (borderId < 0) {
            borderId = int(borders.size());
            borders.append(border);
        }
        int numFmtId = NumberFormat::builtinId(f.numberFormat);
        if (f.numberFormat.compare(QLatin1String("General"), Qt::CaseInsensitive) == 0) {
            numFmtId = 0;
        }
        if (numFmtId < 0) {
            auto it = customFormats.constFind(f.numberFormat);
            if (it == customFormats.constEnd()) {
                it = customFormats.insert(f.numberFormat, 164 + int(customFormats.size()));
            }
            numFmtId = it.value();
        }
        m_styleToXf.insert(styleId, int(xfs.size()));
        xfs.append({numFmtId, fontId, fillId, borderId, &f});
    }

    XmlDocument doc;
    QXmlStreamWriter &x = doc.xml;
    x.writeStartElement(QStringLiteral("styleSheet"));
    x.writeDefaultNamespace(NsMain);

    if (!customFormats.isEmpty()) {
        x.writeStartElement(QStringLiteral("numFmts"));
        x.writeAttribute(QStringLiteral("count"), QString::number(customFormats.size()));
        QList<QPair<int, QString>> sorted;
        for (auto it = customFormats.cbegin(); it != customFormats.cend(); ++it) {
            sorted.append({it.value(), it.key()});
        }
        std::sort(sorted.begin(), sorted.end());
        for (const auto &nf : std::as_const(sorted)) {
            x.writeEmptyElement(QStringLiteral("numFmt"));
            x.writeAttribute(QStringLiteral("numFmtId"), QString::number(nf.first));
            x.writeAttribute(QStringLiteral("formatCode"), nf.second);
        }
        x.writeEndElement();
    }

    x.writeStartElement(QStringLiteral("fonts"));
    x.writeAttribute(QStringLiteral("count"), QString::number(fonts.size()));
    for (const FontKey &f : std::as_const(fonts)) {
        x.writeStartElement(QStringLiteral("font"));
        // CT_Font child order: b, i, strike, condense, extend, outline, shadow, u, vertAlign, sz, color, name, family, charset, scheme
        if (f.bold) {
            x.writeEmptyElement(QStringLiteral("b"));
        }
        if (f.italic) {
            x.writeEmptyElement(QStringLiteral("i"));
        }
        if (f.strike) {
            x.writeEmptyElement(QStringLiteral("strike"));
        }
        if (f.underline == int(CellFormat::Underline::Single)) {
            x.writeEmptyElement(QStringLiteral("u"));
        } else if (f.underline == int(CellFormat::Underline::Double)) {
            x.writeEmptyElement(QStringLiteral("u"));
            x.writeAttribute(QStringLiteral("val"), QStringLiteral("double"));
        }
        x.writeEmptyElement(QStringLiteral("sz"));
        x.writeAttribute(QStringLiteral("val"), number(f.size));
        x.writeEmptyElement(QStringLiteral("color"));
        if (f.hasColor) {
            x.writeAttribute(QStringLiteral("rgb"), argb(QColor::fromRgb(f.color)));
        } else {
            x.writeAttribute(QStringLiteral("theme"), QStringLiteral("1"));
        }
        x.writeEmptyElement(QStringLiteral("name"));
        x.writeAttribute(QStringLiteral("val"), f.family);
        x.writeEmptyElement(QStringLiteral("family"));
        x.writeAttribute(QStringLiteral("val"), QStringLiteral("2"));
        x.writeEndElement();
    }
    x.writeEndElement();

    x.writeStartElement(QStringLiteral("fills"));
    x.writeAttribute(QStringLiteral("count"), QString::number(fills.size() + 2));
    // The first two fills are reserved by Microsoft Excel.
    x.writeStartElement(QStringLiteral("fill"));
    x.writeEmptyElement(QStringLiteral("patternFill"));
    x.writeAttribute(QStringLiteral("patternType"), QStringLiteral("none"));
    x.writeEndElement();
    x.writeStartElement(QStringLiteral("fill"));
    x.writeEmptyElement(QStringLiteral("patternFill"));
    x.writeAttribute(QStringLiteral("patternType"), QStringLiteral("gray125"));
    x.writeEndElement();
    for (QRgb rgb : std::as_const(fills)) {
        x.writeStartElement(QStringLiteral("fill"));
        x.writeStartElement(QStringLiteral("patternFill"));
        x.writeAttribute(QStringLiteral("patternType"), QStringLiteral("solid"));
        x.writeEmptyElement(QStringLiteral("fgColor"));
        x.writeAttribute(QStringLiteral("rgb"), argb(QColor::fromRgb(rgb)));
        x.writeEmptyElement(QStringLiteral("bgColor"));
        x.writeAttribute(QStringLiteral("indexed"), QStringLiteral("64"));
        x.writeEndElement();
        x.writeEndElement();
    }
    x.writeEndElement();

    x.writeStartElement(QStringLiteral("borders"));
    x.writeAttribute(QStringLiteral("count"), QString::number(borders.size()));
    for (const auto &b : std::as_const(borders)) {
        x.writeStartElement(QStringLiteral("border"));
        const char *names[] = {"left", "right", "top", "bottom"};
        for (int side = 0; side < 4; ++side) {
            const CellBorder &edge = b[side];
            if (edge.isNone()) {
                x.writeEmptyElement(QString::fromLatin1(names[side]));
                continue;
            }
            x.writeStartElement(QString::fromLatin1(names[side]));
            x.writeAttribute(QStringLiteral("style"), borderStyleName(edge.style));
            x.writeEmptyElement(QStringLiteral("color"));
            if (edge.color.isValid()) {
                x.writeAttribute(QStringLiteral("rgb"), argb(edge.color));
            } else {
                x.writeAttribute(QStringLiteral("auto"), QStringLiteral("1"));
            }
            x.writeEndElement();
        }
        x.writeEmptyElement(QStringLiteral("diagonal"));
        x.writeEndElement();
    }
    x.writeEndElement();

    x.writeStartElement(QStringLiteral("cellStyleXfs"));
    x.writeAttribute(QStringLiteral("count"), QStringLiteral("1"));
    x.writeEmptyElement(QStringLiteral("xf"));
    x.writeAttribute(QStringLiteral("numFmtId"), QStringLiteral("0"));
    x.writeAttribute(QStringLiteral("fontId"), QStringLiteral("0"));
    x.writeAttribute(QStringLiteral("fillId"), QStringLiteral("0"));
    x.writeAttribute(QStringLiteral("borderId"), QStringLiteral("0"));
    x.writeEndElement();

    x.writeStartElement(QStringLiteral("cellXfs"));
    x.writeAttribute(QStringLiteral("count"), QString::number(xfs.size()));
    for (const Xf &xf : std::as_const(xfs)) {
        const CellFormat &f = *xf.format;
        const QString h = horizontalName(f.horizontalAlignment);
        const QString v = verticalName(f.verticalAlignment);
        const bool hasAlignment = !h.isEmpty() || !v.isEmpty() || f.wrapText || f.shrinkToFit || f.indent || f.rotation;
        const bool hasProtection = !f.locked || f.hidden;
        x.writeStartElement(QStringLiteral("xf"));
        x.writeAttribute(QStringLiteral("numFmtId"), QString::number(xf.numFmtId));
        x.writeAttribute(QStringLiteral("fontId"), QString::number(xf.fontId));
        x.writeAttribute(QStringLiteral("fillId"), QString::number(xf.fillId));
        x.writeAttribute(QStringLiteral("borderId"), QString::number(xf.borderId));
        x.writeAttribute(QStringLiteral("xfId"), QStringLiteral("0"));
        if (xf.numFmtId) {
            x.writeAttribute(QStringLiteral("applyNumberFormat"), QStringLiteral("1"));
        }
        if (xf.fontId) {
            x.writeAttribute(QStringLiteral("applyFont"), QStringLiteral("1"));
        }
        if (xf.fillId) {
            x.writeAttribute(QStringLiteral("applyFill"), QStringLiteral("1"));
        }
        if (xf.borderId) {
            x.writeAttribute(QStringLiteral("applyBorder"), QStringLiteral("1"));
        }
        if (hasAlignment) {
            x.writeAttribute(QStringLiteral("applyAlignment"), QStringLiteral("1"));
        }
        if (hasProtection) {
            x.writeAttribute(QStringLiteral("applyProtection"), QStringLiteral("1"));
        }
        if (hasAlignment) {
            x.writeEmptyElement(QStringLiteral("alignment"));
            if (!h.isEmpty()) {
                x.writeAttribute(QStringLiteral("horizontal"), h);
            }
            if (!v.isEmpty()) {
                x.writeAttribute(QStringLiteral("vertical"), v);
            }
            if (f.rotation) {
                const int rotation = f.rotation < 0 ? 90 - f.rotation : f.rotation;
                x.writeAttribute(QStringLiteral("textRotation"), QString::number(rotation));
            }
            if (f.wrapText) {
                x.writeAttribute(QStringLiteral("wrapText"), QStringLiteral("1"));
            }
            if (f.indent) {
                x.writeAttribute(QStringLiteral("indent"), QString::number(f.indent));
            }
            if (f.shrinkToFit) {
                x.writeAttribute(QStringLiteral("shrinkToFit"), QStringLiteral("1"));
            }
        }
        if (hasProtection) {
            x.writeEmptyElement(QStringLiteral("protection"));
            if (!f.locked) {
                x.writeAttribute(QStringLiteral("locked"), QStringLiteral("0"));
            }
            if (f.hidden) {
                x.writeAttribute(QStringLiteral("hidden"), QStringLiteral("1"));
            }
        }
        x.writeEndElement();
    }
    x.writeEndElement();

    x.writeStartElement(QStringLiteral("cellStyles"));
    x.writeAttribute(QStringLiteral("count"), QStringLiteral("1"));
    x.writeEmptyElement(QStringLiteral("cellStyle"));
    x.writeAttribute(QStringLiteral("name"), QStringLiteral("Normal"));
    x.writeAttribute(QStringLiteral("xfId"), QStringLiteral("0"));
    x.writeAttribute(QStringLiteral("builtinId"), QStringLiteral("0"));
    x.writeEndElement();

    x.writeEndElement(); // styleSheet
    return doc.finish();
}

QByteArray XlsxWriter::sharedStringsPart() const
{
    XmlDocument doc;
    QXmlStreamWriter &x = doc.xml;
    x.writeStartElement(QStringLiteral("sst"));
    x.writeDefaultNamespace(NsMain);
    x.writeAttribute(QStringLiteral("count"), QString::number(m_sharedStringCount));
    x.writeAttribute(QStringLiteral("uniqueCount"), QString::number(m_sharedStrings.size()));
    for (const QString &s : m_sharedStrings) {
        x.writeStartElement(QStringLiteral("si"));
        x.writeStartElement(QStringLiteral("t"));
        if (!s.isEmpty() && (s.front().isSpace() || s.back().isSpace() || s.contains(u'\n'))) {
            x.writeAttribute(QStringLiteral("xml:space"), QStringLiteral("preserve"));
        }
        x.writeCharacters(s);
        x.writeEndElement();
        x.writeEndElement();
    }
    x.writeEndElement();
    return doc.finish();
}

QByteArray XlsxWriter::sheetPart(Sheet *sheet)
{
    XmlDocument doc;
    QXmlStreamWriter &x = doc.xml;
    x.writeStartElement(QStringLiteral("worksheet"));
    x.writeDefaultNamespace(NsMain);
    x.writeNamespace(NsRel, QStringLiteral("r"));

    if (sheet->tabColor().isValid()) {
        x.writeStartElement(QStringLiteral("sheetPr"));
        x.writeEmptyElement(QStringLiteral("tabColor"));
        x.writeAttribute(QStringLiteral("rgb"), argb(sheet->tabColor()));
        x.writeEndElement();
    }

    const CellRange used = sheet->usedRange();
    x.writeEmptyElement(QStringLiteral("dimension"));
    x.writeAttribute(QStringLiteral("ref"), used.isValid() ? used.toString() : QStringLiteral("A1"));

    x.writeStartElement(QStringLiteral("sheetViews"));
    x.writeStartElement(QStringLiteral("sheetView"));
    if (!sheet->showGridlines()) {
        x.writeAttribute(QStringLiteral("showGridLines"), QStringLiteral("0"));
    }
    if (!sheet->showHeadings()) {
        x.writeAttribute(QStringLiteral("showRowColHeaders"), QStringLiteral("0"));
    }
    if (sheet->zoom() != 100) {
        x.writeAttribute(QStringLiteral("zoomScale"), QString::number(sheet->zoom()));
    }
    if (m_workbook->indexOf(sheet) == 0) {
        x.writeAttribute(QStringLiteral("tabSelected"), QStringLiteral("1"));
    }
    x.writeAttribute(QStringLiteral("workbookViewId"), QStringLiteral("0"));
    QString activePane;
    if (sheet->frozenRows() > 0 || sheet->frozenColumns() > 0) {
        // CT_Pane: frozen split; the active pane is the scrollable one.
        activePane = sheet->frozenRows() && sheet->frozenColumns() ? QStringLiteral("bottomRight")
            : sheet->frozenRows()                                  ? QStringLiteral("bottomLeft")
                                                                   : QStringLiteral("topRight");
        x.writeEmptyElement(QStringLiteral("pane"));
        if (sheet->frozenColumns()) {
            x.writeAttribute(QStringLiteral("xSplit"), QString::number(sheet->frozenColumns()));
        }
        if (sheet->frozenRows()) {
            x.writeAttribute(QStringLiteral("ySplit"), QString::number(sheet->frozenRows()));
        }
        x.writeAttribute(QStringLiteral("topLeftCell"), CellPosition(sheet->frozenRows(), sheet->frozenColumns()).toString());
        x.writeAttribute(QStringLiteral("activePane"), activePane);
        x.writeAttribute(QStringLiteral("state"), QStringLiteral("frozen"));
    }
    x.writeEmptyElement(QStringLiteral("selection"));
    if (!activePane.isEmpty()) {
        x.writeAttribute(QStringLiteral("pane"), activePane);
    }
    x.writeAttribute(QStringLiteral("activeCell"), sheet->activeCell().toString());
    x.writeAttribute(QStringLiteral("sqref"), sheet->activeCell().toString());
    x.writeEndElement();
    x.writeEndElement();

    x.writeEmptyElement(QStringLiteral("sheetFormatPr"));
    x.writeAttribute(QStringLiteral("defaultColWidth"), number(XlsxReader::pointsToColumnWidth(sheet->defaultColumnWidth())));
    x.writeAttribute(QStringLiteral("defaultRowHeight"), number(sheet->defaultRowHeight()));
    x.writeAttribute(QStringLiteral("customHeight"), QStringLiteral("1"));

    // Columns with custom width or hidden.
    QList<int> columns = sheet->columnWidths().keys();
    for (int c : sheet->hiddenColumns()) {
        if (!columns.contains(c)) {
            columns.append(c);
        }
    }
    std::sort(columns.begin(), columns.end());
    if (!columns.isEmpty()) {
        x.writeStartElement(QStringLiteral("cols"));
        for (int c : std::as_const(columns)) {
            x.writeEmptyElement(QStringLiteral("col"));
            x.writeAttribute(QStringLiteral("min"), QString::number(c + 1));
            x.writeAttribute(QStringLiteral("max"), QString::number(c + 1));
            x.writeAttribute(QStringLiteral("width"), number(XlsxReader::pointsToColumnWidth(sheet->columnWidth(c))));
            if (sheet->hasCustomColumnWidth(c)) {
                x.writeAttribute(QStringLiteral("customWidth"), QStringLiteral("1"));
            }
            if (sheet->isColumnHidden(c)) {
                x.writeAttribute(QStringLiteral("hidden"), QStringLiteral("1"));
            }
        }
        x.writeEndElement();
    }

    // Group cells by row.
    QMap<int, QMap<int, const Cell *>> rows;
    for (auto it = sheet->cells().cbegin(); it != sheet->cells().cend(); ++it) {
        const CellPosition pos = Sheet::positionFromKey(it.key());
        rows[pos.row].insert(pos.column, &it.value());
    }
    for (auto it = sheet->rowHeights().cbegin(); it != sheet->rowHeights().cend(); ++it) {
        rows[it.key()];
    }
    for (int r : sheet->hiddenRows()) {
        rows[r];
    }

    x.writeStartElement(QStringLiteral("sheetData"));
    for (auto rowIt = rows.cbegin(); rowIt != rows.cend(); ++rowIt) {
        const int r = rowIt.key();
        x.writeStartElement(QStringLiteral("row"));
        x.writeAttribute(QStringLiteral("r"), QString::number(r + 1));
        if (sheet->hasCustomRowHeight(r)) {
            x.writeAttribute(QStringLiteral("ht"), number(sheet->rowHeight(r)));
            x.writeAttribute(QStringLiteral("customHeight"), QStringLiteral("1"));
        }
        if (sheet->isRowHidden(r)) {
            x.writeAttribute(QStringLiteral("hidden"), QStringLiteral("1"));
        }
        for (auto cellIt = rowIt.value().cbegin(); cellIt != rowIt.value().cend(); ++cellIt) {
            const Cell &cell = *cellIt.value();
            const QString ref = CellPosition(r, cellIt.key()).toString();
            x.writeStartElement(QStringLiteral("c"));
            x.writeAttribute(QStringLiteral("r"), ref);
            const int xf = m_styleToXf.value(cell.styleId, 0);
            if (xf) {
                x.writeAttribute(QStringLiteral("s"), QString::number(xf));
            }
            const Value &v = cell.value;
            if (cell.hasFormula()) {
                switch (v.type()) {
                case Value::Type::Text:
                    x.writeAttribute(QStringLiteral("t"), QStringLiteral("str"));
                    break;
                case Value::Type::Boolean:
                    x.writeAttribute(QStringLiteral("t"), QStringLiteral("b"));
                    break;
                case Value::Type::Error:
                    x.writeAttribute(QStringLiteral("t"), QStringLiteral("e"));
                    break;
                default:
                    break;
                }
                if (cell.preferFileValue) {
                    // Keep array formulas as array formulas (CT_CellFormula t="array").
                    const CellPosition here(r, cellIt.key());
                    const CellRange range = cell.arrayRange.isValid() && cell.arrayRange.topLeft() == here ? cell.arrayRange : CellRange(here);
                    x.writeStartElement(QStringLiteral("f"));
                    x.writeAttribute(QStringLiteral("t"), QStringLiteral("array"));
                    x.writeAttribute(QStringLiteral("ref"), range.toString());
                    x.writeCharacters(FormulaConverter::toOoxml(cell.formula));
                    x.writeEndElement();
                } else {
                    x.writeTextElement(QStringLiteral("f"), FormulaConverter::toOoxml(cell.formula));
                }
                if (!v.isEmpty()) {
                    x.writeTextElement(QStringLiteral("v"),
                                       v.isNumber() ? number(v.asNumber())
                                                    : (v.isBoolean() ? (v.asBoolean() ? QStringLiteral("1") : QStringLiteral("0")) : v.toText()));
                }
            } else {
                switch (v.type()) {
                case Value::Type::Empty:
                    break;
                case Value::Type::Number:
                    x.writeTextElement(QStringLiteral("v"), number(v.asNumber()));
                    break;
                case Value::Type::Text:
                    x.writeAttribute(QStringLiteral("t"), QStringLiteral("s"));
                    x.writeTextElement(QStringLiteral("v"), QString::number(sharedStringIndex(v.asText())));
                    break;
                case Value::Type::Boolean:
                    x.writeAttribute(QStringLiteral("t"), QStringLiteral("b"));
                    x.writeTextElement(QStringLiteral("v"), v.asBoolean() ? QStringLiteral("1") : QStringLiteral("0"));
                    break;
                case Value::Type::Error:
                    x.writeAttribute(QStringLiteral("t"), QStringLiteral("e"));
                    x.writeTextElement(QStringLiteral("v"), v.toText());
                    break;
                }
            }
            x.writeEndElement(); // c
        }
        x.writeEndElement(); // row
    }
    x.writeEndElement(); // sheetData

    const AutoFilter &filter = sheet->autoFilter();
    if (filter.isValid()) {
        x.writeStartElement(QStringLiteral("autoFilter"));
        x.writeAttribute(QStringLiteral("ref"), filter.range.toString());
        for (auto it = filter.columns.cbegin(); it != filter.columns.cend(); ++it) {
            const FilterColumn &column = it.value();
            x.writeStartElement(QStringLiteral("filterColumn"));
            x.writeAttribute(QStringLiteral("colId"), QString::number(it.key()));
            if (column.type == FilterColumn::Type::Custom) {
                x.writeStartElement(QStringLiteral("customFilters"));
                if (column.matchAll && column.criteria.size() > 1) {
                    x.writeAttribute(QStringLiteral("and"), QStringLiteral("1"));
                }
                for (const FilterCriterion &criterion : column.criteria) {
                    static const char *const names[] = {nullptr, "notEqual", "greaterThan", "greaterThanOrEqual", "lessThan", "lessThanOrEqual"};
                    x.writeEmptyElement(QStringLiteral("customFilter"));
                    if (const char *name = names[int(criterion.op)]) { // "equal" is the default
                        x.writeAttribute(QStringLiteral("operator"), QLatin1String(name));
                    }
                    // A single space stands for blank cells.
                    x.writeAttribute(QStringLiteral("val"), criterion.value.isEmpty() ? QStringLiteral(" ") : criterion.value);
                }
                x.writeEndElement();
            } else {
                x.writeStartElement(QStringLiteral("filters"));
                if (column.blanks) {
                    x.writeAttribute(QStringLiteral("blank"), QStringLiteral("1"));
                }
                for (const QString &value : column.values) {
                    x.writeEmptyElement(QStringLiteral("filter"));
                    x.writeAttribute(QStringLiteral("val"), value);
                }
                for (const FilterDateGroup &g : column.dateGroups) {
                    x.writeEmptyElement(QStringLiteral("dateGroupItem"));
                    x.writeAttribute(QStringLiteral("year"), QString::number(g.year));
                    if (g.grouping != FilterDateGroup::Grouping::Year) {
                        x.writeAttribute(QStringLiteral("month"), QString::number(g.month));
                    }
                    if (g.grouping == FilterDateGroup::Grouping::Day) {
                        x.writeAttribute(QStringLiteral("day"), QString::number(g.day));
                    }
                    x.writeAttribute(QStringLiteral("dateTimeGrouping"),
                                     g.grouping == FilterDateGroup::Grouping::Year        ? QStringLiteral("year")
                                         : g.grouping == FilterDateGroup::Grouping::Month ? QStringLiteral("month")
                                                                                          : QStringLiteral("day"));
                }
                x.writeEndElement();
            }
            x.writeEndElement(); // filterColumn
        }
        x.writeEndElement(); // autoFilter
    }

    if (!sheet->merges().isEmpty()) {
        x.writeStartElement(QStringLiteral("mergeCells"));
        x.writeAttribute(QStringLiteral("count"), QString::number(sheet->merges().size()));
        for (const CellRange &m : sheet->merges()) {
            x.writeEmptyElement(QStringLiteral("mergeCell"));
            x.writeAttribute(QStringLiteral("ref"), m.toString());
        }
        x.writeEndElement();
    }

    const PageSetup &setup = sheet->pageSetup();
    if (setup.printGridlines || setup.printHeadings) {
        x.writeEmptyElement(QStringLiteral("printOptions"));
        if (setup.printHeadings) {
            x.writeAttribute(QStringLiteral("headings"), QStringLiteral("1"));
        }
        if (setup.printGridlines) {
            x.writeAttribute(QStringLiteral("gridLines"), QStringLiteral("1"));
        }
    }
    x.writeEmptyElement(QStringLiteral("pageMargins"));
    x.writeAttribute(QStringLiteral("left"), number(setup.margins.left()));
    x.writeAttribute(QStringLiteral("right"), number(setup.margins.right()));
    x.writeAttribute(QStringLiteral("top"), number(setup.margins.top()));
    x.writeAttribute(QStringLiteral("bottom"), number(setup.margins.bottom()));
    x.writeAttribute(QStringLiteral("header"), QStringLiteral("0.3"));
    x.writeAttribute(QStringLiteral("footer"), QStringLiteral("0.3"));

    int paper = 0;
    if (setup.paperSize == u"Letter") {
        paper = 1;
    } else if (setup.paperSize == u"Legal") {
        paper = 5;
    } else if (setup.paperSize == u"A4") {
        paper = 9;
    } else if (setup.paperSize == u"A3") {
        paper = 8;
    } else if (setup.paperSize == u"A5") {
        paper = 11;
    }
    if (paper || setup.orientation == QPageLayout::Landscape || setup.scale != 100) {
        x.writeEmptyElement(QStringLiteral("pageSetup"));
        if (paper) {
            x.writeAttribute(QStringLiteral("paperSize"), QString::number(paper));
        }
        if (setup.scale != 100) {
            x.writeAttribute(QStringLiteral("scale"), QString::number(setup.scale));
        }
        x.writeAttribute(QStringLiteral("orientation"), setup.orientation == QPageLayout::Landscape ? QStringLiteral("landscape") : QStringLiteral("portrait"));
    }

    x.writeEndElement(); // worksheet
    return doc.finish();
}

DocumentIO::Result XlsxWriter::write(QIODevice *device, Workbook *workbook)
{
    DocumentIO::Result result;
    m_workbook = workbook;
    m_styleToXf.clear();
    m_sharedStrings.clear();
    m_sharedStringIndex.clear();
    m_sharedStringCount = 0;

    KZip zip(device);
    if (!zip.open(QIODevice::WriteOnly)) {
        result.errorMessage = i18n("Could not create the file: %1", zip.errorString());
        return result;
    }
    zip.setCompression(KZip::DeflateCompression);

    // Styles first: sheets need the style → xf mapping. Shared strings last: sheets fill the table.
    const QByteArray styles = stylesPart();
    QList<QByteArray> sheets;
    for (int i = 0; i < workbook->sheetCount(); ++i) {
        sheets.append(sheetPart(workbook->sheet(i)));
    }

    bool ok = true;
    ok &= zip.writeFile(QStringLiteral("[Content_Types].xml"), contentTypes());
    ok &= zip.writeFile(QStringLiteral("_rels/.rels"), rootRelationships());
    ok &= zip.writeFile(QStringLiteral("docProps/app.xml"), appProperties());
    ok &= zip.writeFile(QStringLiteral("docProps/core.xml"), coreProperties());
    ok &= zip.writeFile(QStringLiteral("xl/workbook.xml"), workbookPart());
    ok &= zip.writeFile(QStringLiteral("xl/_rels/workbook.xml.rels"), workbookRelationships());
    ok &= zip.writeFile(QStringLiteral("xl/styles.xml"), styles);
    for (int i = 0; i < sheets.size(); ++i) {
        ok &= zip.writeFile(QStringLiteral("xl/worksheets/sheet%1.xml").arg(i + 1), sheets[i]);
    }
    ok &= zip.writeFile(QStringLiteral("xl/sharedStrings.xml"), sharedStringsPart());

    if (!ok || !zip.close()) {
        result.errorMessage = i18n("Could not write the file: %1", zip.errorString());
        return result;
    }
    result.success = true;
    return result;
}
