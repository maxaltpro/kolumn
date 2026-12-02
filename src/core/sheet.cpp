/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "sheet.h"

QString Cell::inputText() const
{
    if (hasFormula()) {
        return u'=' + formula;
    }
    return value.toText();
}

Sheet::Sheet(const QString &name)
{
    m_data.name = name;
}

const Cell *Sheet::cell(int row, int column) const
{
    const auto it = m_data.cells.constFind(key(row, column));
    return it == m_data.cells.constEnd() ? nullptr : &it.value();
}

Cell *Sheet::mutableCell(int row, int column)
{
    const auto it = m_data.cells.find(key(row, column));
    return it == m_data.cells.end() ? nullptr : &it.value();
}

void Sheet::setCell(int row, int column, const Cell &cell)
{
    if (cell.isEmpty()) {
        removeCell(row, column);
        return;
    }
    m_data.cells.insert(key(row, column), cell);
    if (!m_usedRangeDirty) {
        m_usedRange = m_usedRange.united(CellRange(row, column, row, column));
    }
}

void Sheet::removeCell(int row, int column)
{
    if (m_data.cells.remove(key(row, column))) {
        m_usedRangeDirty = true;
    }
}

CellRange Sheet::usedRange() const
{
    if (m_usedRangeDirty) {
        CellRange range;
        for (auto it = m_data.cells.cbegin(); it != m_data.cells.cend(); ++it) {
            const CellPosition pos = positionFromKey(it.key());
            range = range.united(CellRange(pos));
        }
        m_usedRange = range;
        m_usedRangeDirty = false;
    }
    return m_usedRange;
}

void Sheet::forEachCellIn(const CellRange &range, const std::function<void(int, int, const Cell &)> &fn) const
{
    const CellRange clipped = range.intersected(usedRange());
    if (!clipped.isValid()) {
        return;
    }
    const qint64 area = qint64(clipped.rowCount()) * clipped.columnCount();
    if (area <= m_data.cells.size()) {
        for (int r = clipped.top; r <= clipped.bottom; ++r) {
            for (int c = clipped.left; c <= clipped.right; ++c) {
                if (const Cell *cellPtr = cell(r, c)) {
                    fn(r, c, *cellPtr);
                }
            }
        }
    } else {
        for (auto it = m_data.cells.cbegin(); it != m_data.cells.cend(); ++it) {
            const CellPosition pos = positionFromKey(it.key());
            if (clipped.contains(pos)) {
                fn(pos.row, pos.column, it.value());
            }
        }
    }
}

double Sheet::columnWidth(int column) const
{
    return m_data.columnWidths.value(column, m_data.defaultColumnWidth);
}

void Sheet::setColumnWidth(int column, double width)
{
    m_data.columnWidths.insert(column, width);
}

void Sheet::resetColumnWidth(int column)
{
    m_data.columnWidths.remove(column);
}

double Sheet::rowHeight(int row) const
{
    return m_data.rowHeights.value(row, m_data.defaultRowHeight);
}

void Sheet::setRowHeight(int row, double height)
{
    m_data.rowHeights.insert(row, height);
}

void Sheet::resetRowHeight(int row)
{
    m_data.rowHeights.remove(row);
}

void Sheet::setColumnHidden(int column, bool hidden)
{
    if (hidden) {
        m_data.hiddenColumns.insert(column);
    } else {
        m_data.hiddenColumns.remove(column);
    }
}

void Sheet::setRowHidden(int row, bool hidden)
{
    if (hidden) {
        m_data.hiddenRows.insert(row);
    } else {
        m_data.hiddenRows.remove(row);
    }
}

void Sheet::addMerge(const CellRange &range, bool replaceOverlapping)
{
    if (!range.isValid() || range.isSingleCell()) {
        return;
    }
    if (replaceOverlapping) {
        removeMergesIn(range);
    }
    m_data.merges.append(range);
    m_mergeIndexDirty = true;
}

bool Sheet::removeMergesIn(const CellRange &range)
{
    const auto removed = m_data.merges.removeIf([&](const CellRange &m) {
        return m.intersects(range);
    });
    if (removed > 0) {
        m_mergeIndexDirty = true;
    }
    return removed > 0;
}

void Sheet::ensureMergeIndex() const
{
    if (!m_mergeIndexDirty) {
        return;
    }
    constexpr int TallMerge = 512;
    m_mergeIndex.clear();
    m_tallMerges.clear();
    for (int i = 0; i < m_data.merges.size(); ++i) {
        const CellRange &m = m_data.merges[i];
        if (m.rowCount() > TallMerge) {
            m_tallMerges.append(i);
            continue;
        }
        for (int r = m.top; r <= m.bottom; ++r) {
            m_mergeIndex[r].append(i);
        }
    }
    m_mergeIndexDirty = false;
}

CellRange Sheet::mergeAt(int row, int column) const
{
    if (m_data.merges.isEmpty()) {
        return {};
    }
    ensureMergeIndex();
    const auto it = m_mergeIndex.constFind(row);
    if (it != m_mergeIndex.constEnd()) {
        for (int i : it.value()) {
            if (m_data.merges[i].contains(row, column)) {
                return m_data.merges[i];
            }
        }
    }
    for (int i : std::as_const(m_tallMerges)) {
        if (m_data.merges[i].contains(row, column)) {
            return m_data.merges[i];
        }
    }
    return {};
}

void Sheet::setData(const SheetData &data)
{
    m_data = data;
    m_usedRangeDirty = true;
    m_mergeIndexDirty = true;
}

void Sheet::shiftCells(Qt::Orientation orientation, int at, int delta)
{
    QHash<quint64, Cell> shifted;
    shifted.reserve(m_data.cells.size());
    const bool rows = orientation == Qt::Vertical;
    const int limit = rows ? SheetLimits::MaxRows : SheetLimits::MaxColumns;
    for (auto it = m_data.cells.cbegin(); it != m_data.cells.cend(); ++it) {
        CellPosition pos = positionFromKey(it.key());
        int &coord = rows ? pos.row : pos.column;
        if (coord >= at) {
            if (delta < 0 && coord < at - delta) {
                continue; // removed
            }
            coord += delta;
            if (coord >= limit) {
                continue; // pushed off the grid
            }
        }
        shifted.insert(key(pos.row, pos.column), it.value());
    }
    m_data.cells = shifted;
    m_usedRangeDirty = true;

    QList<CellRange> merges;
    for (CellRange m : std::as_const(m_data.merges)) {
        int &lo = rows ? m.top : m.left;
        int &hi = rows ? m.bottom : m.right;
        if (delta > 0) {
            if (lo >= at) {
                lo += delta;
            }
            if (hi >= at) {
                hi += delta;
            }
        } else {
            const int end = at - delta - 1;
            auto map = [&](int v, bool low) {
                if (v < at) {
                    return v;
                }
                if (v > end) {
                    return v + delta;
                }
                return low ? at : at - 1;
            };
            lo = map(lo, true);
            hi = map(hi, false);
        }
        if (m.isValid() && !m.isSingleCell() && (rows ? m.bottom : m.right) < limit) {
            merges.append(m);
        }
    }
    m_data.merges = merges;
    m_mergeIndexDirty = true;

    // The AutoFilter moves with its cells; it goes away with its header row.
    AutoFilter &filter = m_data.autoFilter;
    if (filter.isValid()) {
        const auto map = [&](int v, bool low) {
            if (v < at) {
                return v;
            }
            if (delta > 0) {
                return v + delta;
            }
            const int end = at - delta - 1;
            return v > end ? v + delta : (low ? at : at - 1);
        };
        const bool headerRemoved = rows && delta < 0 && filter.range.top >= at && filter.range.top < at - delta;
        CellRange range = filter.range;
        QMap<int, FilterColumn> columns;
        if (rows) {
            range.top = map(range.top, true);
            range.bottom = map(range.bottom, false);
            columns = filter.columns;
        } else {
            range.left = map(range.left, true);
            range.right = map(range.right, false);
            for (auto it = filter.columns.cbegin(); it != filter.columns.cend(); ++it) {
                const int column = filter.range.left + it.key();
                if (delta < 0 && column >= at && column < at - delta) {
                    continue; // removed with its column
                }
                columns.insert((column >= at ? column + delta : column) - range.left, it.value());
            }
        }
        if (headerRemoved || !range.isValid() || range.bottom >= SheetLimits::MaxRows || range.right >= SheetLimits::MaxColumns) {
            filter = AutoFilter();
        } else {
            filter.range = range;
            filter.columns = columns;
        }
    }
}

CellRange Sheet::currentRegion(const CellPosition &pos) const
{
    const CellRange used = usedRange();
    if (!used.isValid()) {
        return {};
    }
    const auto hasContent = [this](int row, int column) {
        const Cell *c = cell(row, column);
        return c && c->hasContent();
    };
    const auto rowHasContent = [&](int row, int left, int right) {
        for (int c = left; c <= right; ++c) {
            if (hasContent(row, c)) {
                return true;
            }
        }
        return false;
    };
    const auto columnHasContent = [&](int column, int top, int bottom) {
        for (int r = top; r <= bottom; ++r) {
            if (hasContent(r, column)) {
                return true;
            }
        }
        return false;
    };
    CellRange region(pos);
    // Grow in every direction (diagonals included) until nothing touches the block any more.
    for (bool grown = true; grown;) {
        grown = false;
        const int l = std::max(region.left - 1, used.left);
        const int r = std::min(region.right + 1, used.right);
        const int t = std::max(region.top - 1, used.top);
        const int b = std::min(region.bottom + 1, used.bottom);
        if (region.top > used.top && rowHasContent(region.top - 1, l, r)) {
            --region.top;
            grown = true;
        }
        if (region.bottom < used.bottom && rowHasContent(region.bottom + 1, l, r)) {
            ++region.bottom;
            grown = true;
        }
        if (region.left > used.left && columnHasContent(region.left - 1, t, b)) {
            --region.left;
            grown = true;
        }
        if (region.right < used.right && columnHasContent(region.right + 1, t, b)) {
            ++region.right;
            grown = true;
        }
    }
    if (region.isSingleCell() && !hasContent(pos.row, pos.column)) {
        return {};
    }
    return region;
}

QMap<int, double> Sheet::shiftMap(const QMap<int, double> &map, int at, int delta)
{
    QMap<int, double> result;
    for (auto it = map.cbegin(); it != map.cend(); ++it) {
        int k = it.key();
        if (k >= at) {
            if (delta < 0 && k < at - delta) {
                continue;
            }
            k += delta;
        }
        result.insert(k, it.value());
    }
    return result;
}

QSet<int> Sheet::shiftSet(const QSet<int> &set, int at, int delta)
{
    QSet<int> result;
    for (int k : set) {
        if (k >= at) {
            if (delta < 0 && k < at - delta) {
                continue;
            }
            k += delta;
        }
        result.insert(k);
    }
    return result;
}

void Sheet::insertRows(int at, int count)
{
    shiftCells(Qt::Vertical, at, count);
    m_data.rowHeights = shiftMap(m_data.rowHeights, at, count);
    m_data.hiddenRows = shiftSet(m_data.hiddenRows, at, count);
}

void Sheet::removeRows(int at, int count)
{
    shiftCells(Qt::Vertical, at, -count);
    m_data.rowHeights = shiftMap(m_data.rowHeights, at, -count);
    m_data.hiddenRows = shiftSet(m_data.hiddenRows, at, -count);
}

void Sheet::insertColumns(int at, int count)
{
    shiftCells(Qt::Horizontal, at, count);
    m_data.columnWidths = shiftMap(m_data.columnWidths, at, count);
    m_data.hiddenColumns = shiftSet(m_data.hiddenColumns, at, count);
}

void Sheet::removeColumns(int at, int count)
{
    shiftCells(Qt::Horizontal, at, -count);
    m_data.columnWidths = shiftMap(m_data.columnWidths, at, -count);
    m_data.hiddenColumns = shiftSet(m_data.hiddenColumns, at, -count);
}
