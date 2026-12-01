/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef CELLPAINTER_H
#define CELLPAINTER_H

#include "core/cellformat.h"
#include "core/value.h"

#include <QColor>
#include <QFont>
#include <QPalette>
#include <QRectF>
#include <QRegion>

class QPainter;

/**
 * Renders a single cell. Shared by the on-screen delegate and printing so
 * both produce the same result.
 */
namespace CellPainter
{

struct Options {
    QString text;
    const CellFormat *format = nullptr;
    QFont font; ///< Already scaled for zoom/printing.
    QColor textColor; ///< Resolved: number-format colour, cell colour, or scheme text colour.
    Value::Type valueType = Value::Type::Empty;
    bool drawGridlines = true;
    QColor gridColor;
    QColor automaticColor; ///< Colour for "automatic" borders: scheme text colour on screen, black in print.
    double scale = 1.0; ///< pixels per point (for indents and border widths)

    // Text overflow ("spill") support
    QRectF textRect; ///< If valid, text is laid out in this rect (clipped to the cell rect).
    bool drawRightGridline = true; ///< False inside a spill.
    bool decorations = true; ///< Fill, gridlines and borders; false to draw only the text.
};

void paint(QPainter *painter, const QRectF &rect, const Options &options);

/// Gridline colour derived from the colour scheme (light grey on light schemes, dark grey on dark).
QColor gridColor(const QPalette &palette);

/**
 * The region whose cells must be painted for a dirty viewport region.
 *
 * Gridlines and borders lie on cell edges, so each cell paints into its
 * neighbours' first pixels (and, with fractional scaling, the dirty
 * rectangle's device pixels round outward as well). A cell repainted on its
 * own erases those pixels; painting the neighbours too, within the same clip,
 * restores them. The result stays inside the viewport: QTableView skips a
 * rectangle that starts above the first row.
 */
QRegion repaintRegion(const QRegion &dirty, const QRect &viewport);

/// Width in pixels needed to show the text unwrapped (for AutoFit).
double preferredWidth(const Options &options);

} // namespace CellPainter

#endif // CELLPAINTER_H
