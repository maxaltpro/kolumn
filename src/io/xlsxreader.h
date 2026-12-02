/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef XLSXREADER_H
#define XLSXREADER_H

#include "core/cellformat.h"
#include "documentio.h"
#include "package.h"

#include <QColor>
#include <QHash>
#include <QList>
#include <QMap>

#include <array>

class QXmlStreamReader;
class Sheet;

/**
 * Reads Office Open XML spreadsheet packages (.xlsx).
 */
class XlsxReader
{
public:
    DocumentIO::Result read(QIODevice *device, Workbook *workbook);

    /// Microsoft Excel column width (characters) → points.
    static double columnWidthToPoints(double characters);
    /// Points → Microsoft Excel column width (characters).
    static double pointsToColumnWidth(double points);

private:
    struct FontRecord {
        QString name;
        double size = 0;
        bool bold = false;
        bool italic = false;
        bool strike = false;
        CellFormat::Underline underline = CellFormat::Underline::None;
        QColor color;
    };
    struct SheetEntry {
        QString name;
        QString path;
        bool hidden = false;
    };

    QByteArray readPart(const QString &path) const;
    QMap<QString, QString> readRelationships(const QString &partPath) const;
    static QString resolveTarget(const QString &basePart, const QString &target);

    void readTheme(const QString &path);
    void readStyles(const QString &path);
    void readSharedStrings(const QString &path);
    void readCoreProperties();
    bool readWorkbook(const QString &path, QList<SheetEntry> &sheets);
    void readSheet(const QString &path, Sheet *sheet);
    void readAutoFilter(QXmlStreamReader &xml, Sheet *sheet);

    QColor readColor(QXmlStreamReader &xml) const;
    QString readRichText(QXmlStreamReader &xml, const QString &endElement);

    mutable Package m_package;
    Workbook *m_workbook = nullptr;
    DocumentIO::Result m_result;

    QList<QColor> m_themeColors;
    QList<QColor> m_indexedColors;
    QStringList m_sharedStrings;
    QHash<int, QString> m_numberFormats;
    QList<FontRecord> m_fonts;
    QList<QColor> m_fills;
    QList<std::array<CellBorder, 4>> m_borders; // left, right, top, bottom
    QList<int> m_xfStyles; // cellXfs index → workbook style id
};

#endif // XLSXREADER_H
