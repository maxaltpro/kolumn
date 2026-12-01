/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CELLREFERENCE_H
#define CELLREFERENCE_H

#include <QHashFunctions>
#include <QString>
#include <QStringView>

/**
 * Grid limits. These match the limits of the Office Open XML (Microsoft Excel 2007+)
 * and LibreOffice Calc (since 7.4) formats, so any file in either format fits.
 */
namespace SheetLimits
{
constexpr int MaxRows = 1048576;
constexpr int MaxColumns = 16384;
/// Microsoft Excel's limit for the text in one cell; longer text is truncated.
constexpr int MaxTextLength = 32767;
}

/**
 * A zero-based cell coordinate.
 */
struct CellPosition {
    int row = -1;
    int column = -1;

    constexpr CellPosition() = default;
    constexpr CellPosition(int r, int c)
        : row(r)
        , column(c)
    {
    }

    bool isValid() const
    {
        return row >= 0 && column >= 0 && row < SheetLimits::MaxRows && column < SheetLimits::MaxColumns;
    }

    /// Returns the position as A1 notation, e.g. "B3".
    QString toString() const;

    /// Parses "B3" or "$B$3". Returns an invalid position on failure.
    static CellPosition fromString(QStringView text, bool *absoluteRow = nullptr, bool *absoluteColumn = nullptr);

    friend bool operator==(const CellPosition &a, const CellPosition &b) = default;
};

inline size_t qHash(const CellPosition &pos, size_t seed = 0)
{
    return qHashMulti(seed, pos.row, pos.column);
}

/**
 * A rectangular, inclusive, zero-based cell range.
 */
struct CellRange {
    int top = -1;
    int left = -1;
    int bottom = -1;
    int right = -1;

    constexpr CellRange() = default;
    constexpr CellRange(int t, int l, int b, int r)
        : top(t)
        , left(l)
        , bottom(b)
        , right(r)
    {
    }
    explicit CellRange(const CellPosition &pos)
        : top(pos.row)
        , left(pos.column)
        , bottom(pos.row)
        , right(pos.column)
    {
    }

    bool isValid() const
    {
        return top >= 0 && left >= 0 && bottom >= top && right >= left;
    }
    int rowCount() const
    {
        return bottom - top + 1;
    }
    int columnCount() const
    {
        return right - left + 1;
    }
    bool isSingleCell() const
    {
        return top == bottom && left == right;
    }
    bool contains(int row, int column) const
    {
        return row >= top && row <= bottom && column >= left && column <= right;
    }
    bool contains(const CellPosition &pos) const
    {
        return contains(pos.row, pos.column);
    }
    bool intersects(const CellRange &other) const
    {
        return !(other.left > right || other.right < left || other.top > bottom || other.bottom < top);
    }
    CellRange intersected(const CellRange &other) const;
    CellRange united(const CellRange &other) const;
    CellPosition topLeft() const
    {
        return {top, left};
    }

    /// Returns "A1:B2", or "A1" for a single cell, "A:A" for full columns, "1:1" for full rows.
    QString toString() const;

    /// Parses "A1", "A1:B2", "A:C" or "3:5" (dollar signs are accepted and ignored).
    static CellRange fromString(QStringView text);

    friend bool operator==(const CellRange &a, const CellRange &b) = default;
};

namespace CellReference
{
/// Converts a zero-based column index into its letter name ("A", "B", … "XFD").
QString columnName(int column);

/// Converts a column name ("A", "xfd") into a zero-based index, or -1.
int columnIndex(QStringView name);

/// Quotes a sheet name for use in a formula if needed: My Sheet → 'My Sheet'.
QString quoteSheetName(const QString &name);
}

#endif // CELLREFERENCE_H
