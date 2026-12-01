/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "sheetprinter.h"

#include "cellpainter.h"
#include "core/numberformat.h"
#include "core/workbook.h"

#include <QPageSize>
#include <QPainter>
#include <QPrinter>

SheetPrinter::SheetPrinter(Workbook *workbook, Sheet *sheet, const QFont &defaultFont)
    : m_workbook(workbook)
    , m_sheet(sheet)
    , m_defaultFont(defaultFont)
{
}

void SheetPrinter::configure(QPrinter *printer) const
{
    const PageSetup &setup = m_sheet->pageSetup();
    QPageSize size = printer->pageLayout().pageSize();
    if (setup.paperSize == u"A4") {
        size = QPageSize(QPageSize::A4);
    } else if (setup.paperSize == u"A3") {
        size = QPageSize(QPageSize::A3);
    } else if (setup.paperSize == u"A5") {
        size = QPageSize(QPageSize::A5);
    } else if (setup.paperSize == u"Letter") {
        size = QPageSize(QPageSize::Letter);
    } else if (setup.paperSize == u"Legal") {
        size = QPageSize(QPageSize::Legal);
    }
    const QMarginsF margins(setup.margins.left() * 25.4, setup.margins.top() * 25.4, setup.margins.right() * 25.4, setup.margins.bottom() * 25.4);
    printer->setPageLayout(QPageLayout(size, setup.orientation, margins, QPageLayout::Millimeter));
}

SheetPrinter::Pagination SheetPrinter::paginate(QPrinter *printer) const
{
    Pagination p;
    const PageSetup &setup = m_sheet->pageSetup();
    CellRange area = setup.printArea.isValid() ? setup.printArea : m_sheet->usedRange();
    if (!area.isValid()) {
        area = CellRange(0, 0, 0, 0);
    }
    // Include merged areas that extend the used range.
    p.scale = printer->resolution() / 72.0 * setup.scale / 100.0;
    const QRectF page = printer->pageLayout().paintRectPixels(printer->resolution());
    const double headingWidth = setup.printHeadings ? 30.0 * p.scale : 0.0;
    const double headingHeight = setup.printHeadings ? m_sheet->defaultRowHeight() * p.scale : 0.0;
    const double usableWidth = page.width() - headingWidth;
    const double usableHeight = page.height() - headingHeight;

    int start = area.left;
    double width = 0;
    for (int c = area.left; c <= area.right; ++c) {
        if (m_sheet->isColumnHidden(c)) {
            continue;
        }
        const double w = m_sheet->columnWidth(c) * p.scale;
        if (width + w > usableWidth && c > start) {
            p.columnBands.append({start, c - 1});
            start = c;
            width = 0;
        }
        width += w;
    }
    p.columnBands.append({start, area.right});

    start = area.top;
    double height = 0;
    for (int r = area.top; r <= area.bottom; ++r) {
        if (m_sheet->isRowHidden(r)) {
            continue;
        }
        const double h = m_sheet->rowHeight(r) * p.scale;
        if (height + h > usableHeight && r > start) {
            p.rowBands.append({start, r - 1});
            start = r;
            height = 0;
        }
        height += h;
    }
    p.rowBands.append({start, area.bottom});
    return p;
}

int SheetPrinter::pageCount(QPrinter *printer) const
{
    const Pagination p = paginate(printer);
    return int(p.columnBands.size() * p.rowBands.size());
}

void SheetPrinter::print(QPrinter *printer) const
{
    const Pagination p = paginate(printer);
    const PageSetup &setup = m_sheet->pageSetup();
    QPainter painter(printer);
    if (!painter.isActive()) {
        return;
    }
    const double scale = p.scale;
    const double headingWidth = setup.printHeadings ? 30.0 * scale : 0.0;
    const double headingHeight = setup.printHeadings ? m_sheet->defaultRowHeight() * scale : 0.0;
    const QLocale locale;

    bool first = true;
    // Microsoft Excel's default page order: down, then over.
    for (const auto &columns : p.columnBands) {
        for (const auto &rows : p.rowBands) {
            if (!first) {
                printer->newPage();
            }
            first = false;

            if (setup.printHeadings) {
                QFont headingFont = m_defaultFont;
                headingFont.setPointSizeF(m_defaultFont.pointSizeF() * setup.scale / 100.0);
                painter.setFont(headingFont);
                painter.setPen(Qt::black);
                double x = headingWidth;
                for (int c = columns.first; c <= columns.second; ++c) {
                    if (m_sheet->isColumnHidden(c)) {
                        continue;
                    }
                    const double w = m_sheet->columnWidth(c) * scale;
                    painter.drawRect(QRectF(x, 0, w, headingHeight));
                    painter.drawText(QRectF(x, 0, w, headingHeight), Qt::AlignCenter, CellReference::columnName(c));
                    x += w;
                }
                double y = headingHeight;
                for (int r = rows.first; r <= rows.second; ++r) {
                    if (m_sheet->isRowHidden(r)) {
                        continue;
                    }
                    const double h = m_sheet->rowHeight(r) * scale;
                    painter.drawRect(QRectF(0, y, headingWidth, h));
                    painter.drawText(QRectF(0, y, headingWidth, h), Qt::AlignCenter, QString::number(r + 1));
                    y += h;
                }
            }

            double y = headingHeight;
            for (int r = rows.first; r <= rows.second; ++r) {
                if (m_sheet->isRowHidden(r)) {
                    continue;
                }
                const double h = m_sheet->rowHeight(r) * scale;
                double x = headingWidth;
                for (int c = columns.first; c <= columns.second; ++c) {
                    if (m_sheet->isColumnHidden(c)) {
                        continue;
                    }
                    const double w = m_sheet->columnWidth(c) * scale;
                    QRectF rect(x, y, w, h);
                    const CellRange merge = m_sheet->mergeAt(r, c);
                    if (merge.isValid() && !(merge.top == r && merge.left == c)) {
                        x += w;
                        continue;
                    }
                    if (merge.isValid()) {
                        double mw = 0;
                        double mh = 0;
                        for (int mc = merge.left; mc <= merge.right; ++mc) {
                            mw += m_sheet->isColumnHidden(mc) ? 0 : m_sheet->columnWidth(mc) * scale;
                        }
                        for (int mr = merge.top; mr <= merge.bottom; ++mr) {
                            mh += m_sheet->isRowHidden(mr) ? 0 : m_sheet->rowHeight(mr) * scale;
                        }
                        rect.setSize(QSizeF(mw, mh));
                    }
                    const Cell *cell = m_sheet->cell(r, c);
                    const CellFormat &f = m_workbook->format(cell ? cell->styleId : 0);
                    CellPainter::Options o;
                    o.format = &f;
                    o.scale = scale;
                    o.drawGridlines = setup.printGridlines;
                    o.gridColor = QColor(0xc0, 0xc0, 0xc0);
                    o.automaticColor = Qt::black;
                    QFont font = m_defaultFont;
                    if (!f.fontFamily.isEmpty()) {
                        font.setFamily(f.fontFamily);
                    }
                    font.setPointSizeF((f.fontSize > 0 ? f.fontSize : m_defaultFont.pointSizeF()) * setup.scale / 100.0);
                    font.setBold(f.bold);
                    font.setItalic(f.italic);
                    font.setUnderline(f.underline != CellFormat::Underline::None);
                    font.setStrikeOut(f.strikeOut);
                    o.font = font;
                    if (cell && cell->hasContent()) {
                        const Value v = m_workbook->cellValue(m_sheet, r, c);
                        const NumberFormat::Result result = NumberFormat::format(v, f.numberFormat, locale, m_workbook->date1904());
                        o.text = result.text;
                        o.valueType = v.type();
                        o.textColor = result.color.isValid() ? result.color : (f.textColor.isValid() ? f.textColor : QColor(Qt::black));
                    } else {
                        o.textColor = Qt::black;
                    }
                    CellPainter::paint(&painter, rect, o);
                    x += w;
                }
                y += h;
            }
        }
    }
}
