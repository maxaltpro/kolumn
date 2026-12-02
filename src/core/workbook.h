/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef WORKBOOK_H
#define WORKBOOK_H

#include "cellformat.h"
#include "sheet.h"

#include <QDateTime>
#include <QHash>
#include <QList>
#include <QObject>

#include <functional>
#include <memory>
#include <vector>

class QUndoStack;

/**
 * Document metadata (OOXML docProps/core.xml, ODF meta.xml).
 */
struct DocumentProperties {
    QString title;
    QString subject;
    QString creator;
    QString keywords;
    QString description;
    QString lastModifiedBy;
    QDateTime created;
    QDateTime modified;
};

/**
 * A spreadsheet document: an ordered list of sheets, a shared table of cell
 * formats, and an undo stack.
 *
 * All user-visible edits go through the editing API below, which records
 * undo commands, recalculates formulas and emits change notifications.
 */
class Workbook : public QObject
{
    Q_OBJECT

public:
    /// A cell write as part of an undoable batch.
    struct CellChange {
        int row;
        int column;
        Cell cell;
    };

    /// Complete document state, used by structural undo commands.
    struct State {
        std::vector<std::shared_ptr<Sheet>> sheets;
        std::vector<SheetData> data;
    };

    explicit Workbook(QObject *parent = nullptr);
    ~Workbook() override;

    /// Creates the usual new, empty workbook with one sheet.
    void initializeEmpty();

    // Sheets
    int sheetCount() const
    {
        return int(m_sheets.size());
    }
    Sheet *sheet(int index) const;
    int indexOf(const Sheet *sheet) const;
    Sheet *sheetByName(const QString &name) const;
    /// Appends a sheet without recording undo (for importers).
    Sheet *appendSheet(const QString &name);
    QString uniqueSheetName(const QString &base = QString()) const;
    static bool isValidSheetName(const QString &name);

    // Formats
    const CellFormat &format(int styleId) const;
    int internFormat(const CellFormat &format);
    const QList<CellFormat> &formats() const
    {
        return m_formats;
    }
    const CellFormat &cellFormat(const Sheet *sheet, int row, int column) const;

    // Evaluation
    /// Returns the (evaluated) value of a cell.
    Value cellValue(Sheet *sheet, int row, int column);
    /// Recalculates all formulas and notifies views.
    void recalculate();
    QList<QPair<Sheet *, CellPosition>> circularReferences() const
    {
        return m_circular;
    }
    bool date1904() const
    {
        return m_date1904;
    }
    void setDate1904(bool enabled)
    {
        m_date1904 = enabled;
    }

    /**
     * The document's default font ("Normal" style). Cells whose format leaves
     * the font empty inherit it. For display, the desktop's general font is
     * used instead when the setting "Use system font for default text" is on
     * (the default), but the original name is preserved when saving.
     */
    QString defaultFontFamily() const
    {
        return m_defaultFontFamily;
    }
    void setDefaultFontFamily(const QString &family)
    {
        m_defaultFontFamily = family;
    }
    double defaultFontSize() const
    {
        return m_defaultFontSize;
    }
    void setDefaultFontSize(double size)
    {
        m_defaultFontSize = size;
    }

    // Metadata
    DocumentProperties &properties()
    {
        return m_properties;
    }
    const DocumentProperties &properties() const
    {
        return m_properties;
    }

    QUndoStack *undoStack() const
    {
        return m_undoStack;
    }

    // ---- Undoable editing API ----

    /// Writes a batch of cells as a single undo step.
    void setCells(Sheet *sheet, const QList<CellChange> &changes, const QString &actionText);
    /// Parses user input like Microsoft Excel does and stores it in one cell.
    void setCellInput(Sheet *sheet, int row, int column, const QString &input);
    /// Modifies the format of every cell in the ranges as a single undo step.
    void modifyFormat(Sheet *sheet, const QList<CellRange> &ranges, const std::function<void(CellFormat &)> &modifier, const QString &actionText);
    /// Clears contents and/or formats.
    enum class ClearMode {
        All,
        Contents,
        Formats,
    };
    void clearCells(Sheet *sheet, const QList<CellRange> &ranges, ClearMode mode);

    void insertRows(Sheet *sheet, int at, int count);
    void removeRows(Sheet *sheet, int at, int count);
    void insertColumns(Sheet *sheet, int at, int count);
    void removeColumns(Sheet *sheet, int at, int count);

    void setColumnWidths(Sheet *sheet, const QList<int> &columns, double width);
    void setRowHeights(Sheet *sheet, const QList<int> &rows, double height);
    void setColumnsHidden(Sheet *sheet, const QList<int> &columns, bool hidden);
    void setRowsHidden(Sheet *sheet, const QList<int> &rows, bool hidden);
    void mergeCells(Sheet *sheet, const CellRange &range, bool center);
    void unmergeCells(Sheet *sheet, const CellRange &range);
    /// One level of a sort: a sheet column and its direction.
    struct SortKey {
        int column;
        bool ascending = true;
    };
    /// Sorts the rows of @p range by @p keys, most significant first. Hidden rows stay
    /// where they are, as in Microsoft Excel.
    void sortRange(Sheet *sheet, const CellRange &range, const QList<SortKey> &keys, bool hasHeader);
    void sortRange(Sheet *sheet, const CellRange &range, int keyColumn, bool ascending, bool hasHeader);

    /// What a column mostly holds, for naming its sort orders and filters.
    enum class ColumnKind {
        Text,
        Number,
        Date,
    };
    ColumnKind columnKind(Sheet *sheet, const CellRange &cells);

    // AutoFilter
    /// The text a cell shows (its value in its number format).
    QString displayText(Sheet *sheet, int row, int column);
    /// Puts an AutoFilter on @p range (its first row holds the headers); an invalid
    /// range removes the filter and shows all its rows again.
    void setAutoFilter(Sheet *sheet, const CellRange &range);
    /// Sets the filter of sheet column @p column (nullptr clears it) and hides the rows that don't match.
    void setFilterColumn(Sheet *sheet, int column, const FilterColumn *filter);
    /// Clears the filters of all columns; the drop-down buttons stay.
    void clearFilters(Sheet *sheet);
    /// Filters again, for data that changed since.
    void reapplyFilter(Sheet *sheet);
    /// The number of data rows of the sheet's filter, and how many of them are shown.
    QPair<int, int> filterRecordCounts(Sheet *sheet) const;

    Sheet *insertSheet(int index, const QString &name = QString());
    void removeSheet(Sheet *sheet);
    void renameSheet(Sheet *sheet, const QString &name);
    void moveSheet(Sheet *sheet, int newIndex);
    void setSheetTabColor(Sheet *sheet, const QColor &color);
    void setSheetHidden(Sheet *sheet, bool hidden);
    /// Generic undoable change of sheet-level settings (page setup, gridlines…).
    void modifySheet(Sheet *sheet, const std::function<void(Sheet *)> &modifier, const QString &actionText);

    // Used by undo commands
    State captureState() const;
    void restoreState(const State &state);
    void applyCellsRaw(Sheet *sheet, const QList<CellChange> &changes);

Q_SIGNALS:
    void cellsChanged(Sheet *sheet, const CellRange &range);
    /// Geometry, merges or structure of a sheet changed; views should fully refresh.
    void sheetLayoutChanged(Sheet *sheet);
    void sheetsChanged();
    void recalculated();

private:
    void applyFilterRaw(Sheet *sheet);
    /// Performs @p operation on the whole document as one snapshot-based undo step.
    void structuralChange(const QString &actionText, const std::function<void()> &operation);
    void adjustFormulas(const std::function<QString(const QString &formula, const Sheet *formulaSheet)> &adjust);

    // Dependency tracking for incremental recalculation
    using CellKey = QPair<Sheet *, quint64>;
    struct RangeDependency {
        CellKey formula;
        Sheet *sheet;
        CellRange range;
    };
    void rebuildDependencies();
    void indexFormula(Sheet *sheet, quint64 key);
    void unindexFormula(const CellKey &formula);
    /// Re-evaluates only the formulas that depend (transitively) on @p changed.
    void recalculateDirty(const QList<CellKey> &changed);
    Value evaluateCell(Sheet *sheet, int row, int column, Cell *cell);

    std::vector<std::shared_ptr<Sheet>> m_sheets;
    QList<CellFormat> m_formats;
    QHash<CellFormat, int> m_formatIndex;
    QUndoStack *m_undoStack;
    DocumentProperties m_properties;
    bool m_date1904 = false;
    QString m_defaultFontFamily;
    double m_defaultFontSize = 11.0;

    quint32 m_generation = 1;
    QSet<QPair<const Sheet *, quint64>> m_evaluating;
    QList<QPair<Sheet *, CellPosition>> m_circular;
    bool m_batchRecalc = false;

    QHash<CellKey, QList<QPair<Sheet *, CellRange>>> m_precedents; ///< formula → what it references
    QHash<CellKey, QSet<CellKey>> m_cellDependents; ///< single cell → formulas referencing it
    QList<RangeDependency> m_rangeDependencies; ///< multi-cell references
    QSet<CellKey> m_volatileCells; ///< formulas using NOW(), RAND(), …
    bool m_dependenciesValid = false;

    friend class FormulaEvaluator;
};

#endif // WORKBOOK_H
