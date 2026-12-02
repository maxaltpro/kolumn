/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SHEET_H
#define SHEET_H

#include "autofilter.h"
#include "cell.h"
#include "cellreference.h"

#include <QColor>
#include <QHash>
#include <QList>
#include <QMap>
#include <QPageLayout>
#include <QSet>

#include <functional>

/**
 * Printing options of a sheet (Page Layout tab).
 */
struct PageSetup {
    QPageLayout::Orientation orientation = QPageLayout::Portrait;
    QString paperSize; ///< QPageSize key; empty = locale default
    QMarginsF margins = QMarginsF(0.7, 0.75, 0.7, 0.75); ///< inches, Microsoft Excel "Normal"
    bool printGridlines = false;
    bool printHeadings = false;
    int scale = 100;
    CellRange printArea;
};

/**
 * All copyable state of a sheet. Kept in one struct so that structural
 * operations can be undone by restoring a snapshot; Qt's implicit sharing
 * makes such snapshots cheap until the next modification.
 */
struct SheetData {
    QString name;
    QHash<quint64, Cell> cells;
    QMap<int, double> columnWidths; ///< points, only non-default ones
    QMap<int, double> rowHeights; ///< points, only non-default ones
    QSet<int> hiddenColumns;
    QSet<int> hiddenRows;
    double defaultColumnWidth = 48.0; ///< points (≈ 8.43 characters, Microsoft Excel's default)
    double defaultRowHeight = 15.0; ///< points
    QList<CellRange> merges;
    AutoFilter autoFilter; ///< invalid range: the sheet has no filter
    QColor tabColor;
    bool hidden = false;
    bool showGridlines = true;
    bool showHeadings = true;
    int zoom = 100;
    int frozenRows = 0; ///< Freeze Panes: rows kept at the top while scrolling
    int frozenColumns = 0; ///< Freeze Panes: columns kept at the left while scrolling
    CellPosition activeCell = CellPosition(0, 0);
    PageSetup pageSetup;
};

/**
 * One worksheet of a Workbook.
 *
 * Direct mutators on this class do not record undo information and do not
 * notify views; editing code goes through Workbook, which does both.
 */
class Sheet
{
public:
    explicit Sheet(const QString &name);

    const QString &name() const
    {
        return m_data.name;
    }
    void setName(const QString &name)
    {
        m_data.name = name;
    }

    static quint64 key(int row, int column)
    {
        return (quint64(quint32(row)) << 32) | quint32(column);
    }
    static CellPosition positionFromKey(quint64 key)
    {
        return {int(key >> 32), int(key & 0xffffffff)};
    }

    /// Returns the cell at the position, or nullptr if it is empty.
    const Cell *cell(int row, int column) const;
    const Cell *cell(const CellPosition &pos) const
    {
        return cell(pos.row, pos.column);
    }
    /// Stores the cell; an empty cell is removed.
    void setCell(int row, int column, const Cell &cell);
    void removeCell(int row, int column);

    const QHash<quint64, Cell> &cells() const
    {
        return m_data.cells;
    }
    /// Mutable access for the evaluator's result cache.
    Cell *mutableCell(int row, int column);

    /// Bounding box of all non-empty cells; invalid if the sheet is empty.
    CellRange usedRange() const;

    /// Calls @p fn for every stored cell inside @p range (unordered).
    void forEachCellIn(const CellRange &range, const std::function<void(int row, int column, const Cell &cell)> &fn) const;

    // Geometry (points)
    double columnWidth(int column) const;
    void setColumnWidth(int column, double width);
    void resetColumnWidth(int column);
    bool hasCustomColumnWidth(int column) const
    {
        return m_data.columnWidths.contains(column);
    }
    double rowHeight(int row) const;
    void setRowHeight(int row, double height);
    void resetRowHeight(int row);
    bool hasCustomRowHeight(int row) const
    {
        return m_data.rowHeights.contains(row);
    }
    double defaultColumnWidth() const
    {
        return m_data.defaultColumnWidth;
    }
    void setDefaultColumnWidth(double width)
    {
        m_data.defaultColumnWidth = width;
    }
    double defaultRowHeight() const
    {
        return m_data.defaultRowHeight;
    }
    void setDefaultRowHeight(double height)
    {
        m_data.defaultRowHeight = height;
    }
    const QMap<int, double> &columnWidths() const
    {
        return m_data.columnWidths;
    }
    const QMap<int, double> &rowHeights() const
    {
        return m_data.rowHeights;
    }

    bool isColumnHidden(int column) const
    {
        return m_data.hiddenColumns.contains(column);
    }
    bool isRowHidden(int row) const
    {
        return m_data.hiddenRows.contains(row);
    }
    void setColumnHidden(int column, bool hidden);
    void setRowHidden(int row, bool hidden);
    const QSet<int> &hiddenColumns() const
    {
        return m_data.hiddenColumns;
    }
    const QSet<int> &hiddenRows() const
    {
        return m_data.hiddenRows;
    }

    // Merged cells
    const QList<CellRange> &merges() const
    {
        return m_data.merges;
    }
    /// Adds a merged range. With @p replaceOverlapping (the default), merges it
    /// intersects are removed first; loaders pass false for speed.
    void addMerge(const CellRange &range, bool replaceOverlapping = true);
    /// Removes all merges intersecting @p range; returns true if any were removed.
    bool removeMergesIn(const CellRange &range);
    /// Returns the merged range covering the position, or an invalid range.
    CellRange mergeAt(int row, int column) const;

    // AutoFilter (raw; the Workbook hides the rows that don't match)
    const AutoFilter &autoFilter() const
    {
        return m_data.autoFilter;
    }
    void setAutoFilter(const AutoFilter &filter)
    {
        m_data.autoFilter = filter;
    }

    /**
     * The block of cells around @p pos that is bounded by empty rows and columns
     * (Microsoft Excel's "current region"); invalid if @p pos and its neighbours are empty.
     */
    CellRange currentRegion(const CellPosition &pos) const;

    // Structure (raw; the Workbook adjusts formulas)
    void insertRows(int at, int count);
    void removeRows(int at, int count);
    void insertColumns(int at, int count);
    void removeColumns(int at, int count);

    // Presentation
    QColor tabColor() const
    {
        return m_data.tabColor;
    }
    void setTabColor(const QColor &color)
    {
        m_data.tabColor = color;
    }
    bool isHidden() const
    {
        return m_data.hidden;
    }
    void setHidden(bool hidden)
    {
        m_data.hidden = hidden;
    }
    bool showGridlines() const
    {
        return m_data.showGridlines;
    }
    void setShowGridlines(bool show)
    {
        m_data.showGridlines = show;
    }
    bool showHeadings() const
    {
        return m_data.showHeadings;
    }
    void setShowHeadings(bool show)
    {
        m_data.showHeadings = show;
    }
    int zoom() const
    {
        return m_data.zoom;
    }
    void setZoom(int zoom)
    {
        m_data.zoom = zoom;
    }
    int frozenRows() const
    {
        return m_data.frozenRows;
    }
    int frozenColumns() const
    {
        return m_data.frozenColumns;
    }
    void setFrozen(int rows, int columns)
    {
        m_data.frozenRows = std::clamp(rows, 0, SheetLimits::MaxRows - 1);
        m_data.frozenColumns = std::clamp(columns, 0, SheetLimits::MaxColumns - 1);
    }
    CellPosition activeCell() const
    {
        return m_data.activeCell;
    }
    void setActiveCell(const CellPosition &pos)
    {
        m_data.activeCell = pos;
    }
    const PageSetup &pageSetup() const
    {
        return m_data.pageSetup;
    }
    void setPageSetup(const PageSetup &setup)
    {
        m_data.pageSetup = setup;
    }

    const SheetData &data() const
    {
        return m_data;
    }
    void setData(const SheetData &data);

private:
    void shiftCells(Qt::Orientation orientation, int at, int delta);
    static QMap<int, double> shiftMap(const QMap<int, double> &map, int at, int delta);
    static QSet<int> shiftSet(const QSet<int> &set, int at, int delta);

    void ensureMergeIndex() const;

    SheetData m_data;
    // Row → indexes into m_data.merges, for fast mergeAt(); tall merges are kept apart.
    mutable QHash<int, QList<int>> m_mergeIndex;
    mutable QList<int> m_tallMerges;
    mutable bool m_mergeIndexDirty = true;
    mutable CellRange m_usedRange;
    mutable bool m_usedRangeDirty = true;
};

#endif // SHEET_H
