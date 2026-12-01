/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef CELLFORMAT_H
#define CELLFORMAT_H

#include <QColor>
#include <QHashFunctions>
#include <QString>

/**
 * A single cell border edge.
 */
struct CellBorder {
    enum class Style {
        None,
        Thin,
        Medium,
        Thick,
        Dashed,
        Dotted,
        Double,
        Hair,
    };

    Style style = Style::None;
    QColor color; ///< Invalid means "automatic" (text colour).

    bool isNone() const
    {
        return style == Style::None;
    }
    friend bool operator==(const CellBorder &a, const CellBorder &b)
    {
        return a.style == b.style && a.color == b.color;
    }
};

/**
 * The complete visual formatting of a cell.
 *
 * Formats are interned in the Workbook's style table and cells refer to them
 * by index, which also maps directly onto the style tables of both file
 * formats (OOXML cellXfs and ODF automatic cell styles).
 *
 * Empty/invalid members mean "inherit the default": the default font comes
 * from the desktop's general font setting, the default colours from the
 * active colour scheme.
 */
struct CellFormat {
    enum class HorizontalAlignment {
        General, ///< Text left, numbers right, booleans/errors centred.
        Left,
        Center,
        Right,
        Fill,
        Justify,
        CenterAcrossSelection,
    };
    enum class VerticalAlignment {
        Bottom,
        Center,
        Top,
        Justify,
    };
    enum class Underline {
        None,
        Single,
        Double,
    };

    // Font
    QString fontFamily;
    double fontSize = 0.0; ///< points; 0 = default
    bool bold = false;
    bool italic = false;
    bool strikeOut = false;
    Underline underline = Underline::None;
    QColor textColor;

    // Fill
    QColor fillColor;

    // Alignment
    HorizontalAlignment horizontalAlignment = HorizontalAlignment::General;
    VerticalAlignment verticalAlignment = VerticalAlignment::Bottom;
    bool wrapText = false;
    bool shrinkToFit = false;
    int indent = 0;
    int rotation = 0; ///< degrees, -90…90; 255 = vertical stacked text

    // Borders
    CellBorder leftBorder;
    CellBorder rightBorder;
    CellBorder topBorder;
    CellBorder bottomBorder;

    // Number
    QString numberFormat = QStringLiteral("General");

    // Protection
    bool locked = true;
    bool hidden = false;

    bool hasBorders() const
    {
        return !leftBorder.isNone() || !rightBorder.isNone() || !topBorder.isNone() || !bottomBorder.isNone();
    }

    friend bool operator==(const CellFormat &a, const CellFormat &b);
};

size_t qHash(const CellFormat &format, size_t seed = 0);

#endif // CELLFORMAT_H
