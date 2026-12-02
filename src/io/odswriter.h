/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef ODSWRITER_H
#define ODSWRITER_H

#include "core/cellreference.h"
#include "documentio.h"

#include <QHash>
#include <QSet>

class QXmlStreamWriter;
class Sheet;
struct CellFormat;

/**
 * Writes OpenDocument spreadsheets (.ods), ODF 1.3 extended conformance.
 */
class OdsWriter
{
public:
    DocumentIO::Result write(QIODevice *device, Workbook *workbook);

private:
    QByteArray manifest() const;
    QByteArray meta() const;
    QByteArray settings() const;
    QByteArray styles() const;
    QByteArray content();

    void collectStyles();
    void writeFontFaces(QXmlStreamWriter &xml) const;
    void writeAutomaticStyles(QXmlStreamWriter &xml);
    void writeCellStyle(QXmlStreamWriter &xml, const QString &name, const CellFormat &format) const;
    void writeNumberStyle(QXmlStreamWriter &xml, const QString &name, const QString &code) const;
    void writeTable(QXmlStreamWriter &xml, Sheet *sheet);
    void writeDatabaseRanges(QXmlStreamWriter &xml);
    void writeCell(QXmlStreamWriter &xml, Sheet *sheet, int row, int column, int repeat, const CellRange &merge);

    QString columnStyleName(double width);
    QString rowStyleName(double height, bool custom);

    Workbook *m_workbook = nullptr;
    QHash<int, QString> m_cellStyleNames; ///< style id → "ce1"
    QHash<QString, QString> m_numberStyleNames; ///< format code → "N1"
    QHash<double, QString> m_columnStyles;
    QHash<QPair<double, bool>, QString> m_rowStyles;
    QSet<QString> m_fontFamilies;
};

#endif // ODSWRITER_H
