/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef XLSXWRITER_H
#define XLSXWRITER_H

#include "documentio.h"

#include <QHash>
#include <QStringList>

class Sheet;

/**
 * Writes Office Open XML spreadsheet packages (.xlsx), transitional
 * conformance, as produced by Microsoft Excel 2007 and later.
 */
class XlsxWriter
{
public:
    DocumentIO::Result write(QIODevice *device, Workbook *workbook);

private:
    QByteArray contentTypes() const;
    QByteArray rootRelationships() const;
    QByteArray appProperties() const;
    QByteArray coreProperties() const;
    QByteArray workbookPart() const;
    QByteArray workbookRelationships() const;
    QByteArray stylesPart();
    QByteArray sharedStringsPart() const;
    QByteArray sheetPart(Sheet *sheet);

    int sharedStringIndex(const QString &text);

    Workbook *m_workbook = nullptr;
    QHash<int, int> m_styleToXf; ///< workbook style id → cellXfs index
    QStringList m_sharedStrings;
    QHash<QString, int> m_sharedStringIndex;
    int m_sharedStringCount = 0;
};

#endif // XLSXWRITER_H
