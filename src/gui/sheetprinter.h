/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef SHEETPRINTER_H
#define SHEETPRINTER_H

#include <QFont>
#include <QList>
#include <QPair>

class QPrinter;
class Sheet;
class Workbook;

/**
 * Paginates and renders a sheet for printing, print preview and PDF export.
 */
class SheetPrinter
{
public:
    SheetPrinter(Workbook *workbook, Sheet *sheet, const QFont &defaultFont);

    /// Applies the sheet's page setup (orientation, paper, margins) to the printer.
    void configure(QPrinter *printer) const;
    void print(QPrinter *printer) const;
    int pageCount(QPrinter *printer) const;

private:
    struct Pagination {
        QList<QPair<int, int>> columnBands; ///< (first, last) column of each page column
        QList<QPair<int, int>> rowBands;
        double scale = 1.0; ///< device pixels per point
    };
    Pagination paginate(QPrinter *printer) const;

    Workbook *m_workbook;
    Sheet *m_sheet;
    QFont m_defaultFont;
};

#endif // SHEETPRINTER_H
