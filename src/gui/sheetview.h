/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SHEETVIEW_H
#define SHEETVIEW_H

#include "celldelegate.h"
#include "core/cellreference.h"

#include <QPointer>
#include <QSet>
#include <QTableView>
#include <QTimer>

class CellDelegate;
class QScrollBar;
class FrozenView;
class Sheet;
class SheetModel;
class Workbook;

/**
 * The grid. A QTableView with Microsoft Excel's keyboard and mouse behaviour.
 */
class SheetView : public QTableView
{
    Q_OBJECT

public:
    enum class Mode {
        Ready,
        Enter,
        Edit,
        Point,
    };
    Q_ENUM(Mode)

    explicit SheetView(QWidget *parent = nullptr);

    void setSheetModel(SheetModel *model);
    SheetModel *sheetModel() const
    {
        return m_model;
    }
    Sheet *sheet() const;
    Workbook *workbook() const;

    /// Re-applies column widths, row heights, hidden rows/columns and merges from the sheet.
    void applyLayout();

    int zoom() const
    {
        return m_zoom;
    }
    void setZoom(int percent);
    double pixelsPerPoint() const;
    /// The desktop's highlight colour (the view's own palette has a transparent one, see updateSelectionPalette()).
    QColor selectionColor() const
    {
        return m_selectionColor;
    }

    /**
     * Text overflow: if text from a cell to the left spills across (row, column),
     * returns {origin column, last column}; otherwise {-1, -1}.
     * Computed once per paint pass.
     */
    QPair<int, int> spillAt(int row, int column) const;

    CellPosition currentCell() const;
    void setCurrentCell(const CellPosition &pos);
    void selectRange(const CellRange &range);
    QList<CellRange> selectedRanges() const;
    /// The range containing the active cell (or the active cell alone).
    CellRange activeRange() const;

    Mode mode() const
    {
        return m_mode;
    }
    bool isPointing() const
    {
        return m_mode == Mode::Point;
    }
    CellEditor *activeEditor() const
    {
        return m_editor;
    }
    /// Opens the editor; @p replace starts with empty content.
    void startEditing(bool replace, const QString &initialText = QString());
    /// Commits the open editor without moving.
    void commitEditing();
    void cancelEditing();

    /// Shows or hides the "marching ants" around a copied range.
    void setCopyRange(const CellRange &range);
    CellRange copyRange() const
    {
        return m_copyRange;
    }

    // Called by CellDelegate
    void registerEditor(CellEditor *editor);

    // Freeze Panes support (used by FrozenView)
    QSet<int> layoutColumns() const;
    QSet<int> layoutRows() const;
    void overlayEditStarted(bool replace);
    void overlayEditorClosed();
    void scrollTo(const QModelIndex &index, ScrollHint hint = EnsureVisible) override;

    /**
     * Scrolling beyond the end of the (limited) range with a scroll bar's arrows or page
     * clicks: call from @p source's actionTriggered. @p source is the grid's scroll bar
     * or one mirroring it.
     */
    void extendScrollRange(QScrollBar *source, Qt::Orientation orientation, int action);

    /**
     * Makes @p view's corner button recognizable as Microsoft Excel's Select All button: a
     * triangle pointing into the grid, highlighted on hover, with a tooltip.
     */
    static void decorateSelectAllButton(QTableView *view);

    /// The filter header cell whose drop-down button is at @p pos of @p view's viewport, or an invalid index.
    QModelIndex filterButtonAt(const QAbstractItemView *view, const QPoint &pos) const;
    /// Handles a click on a filter drop-down button in @p view (the grid or a frozen pane); true if it was one.
    bool filterButtonPress(QAbstractItemView *view, QMouseEvent *event);

Q_SIGNALS:
    void currentCellChanged(const CellPosition &pos);
    void selectionRangesChanged();
    void modeChanged(SheetView::Mode mode);
    void editorTextChanged(const QString &text);
    void zoomChanged(int percent);
    void deleteRequested();
    void fillSelectionRequested(const QString &text);
    void autoFillRequested(const CellRange &source, const CellRange &target);
    void sheetSwitchRequested(int delta);
    /// The drop-down of the filter header at (@p row, @p column) was opened; @p cell is its rectangle on screen.
    void filterMenuRequested(int row, int column, const QRect &cell);
    void columnWidthsChanged(const QList<int> &columns, double widthPoints);
    void rowHeightsChanged(const QList<int> &rows, double heightPoints);
    void autoFitColumnsRequested(const QList<int> &columns);
    void headerContextMenuRequested(Qt::Orientation orientation, int section, const QPoint &globalPos);

protected:
    void keyPressEvent(QKeyEvent *event) override;
    QModelIndex moveCursor(CursorAction action, Qt::KeyboardModifiers modifiers) override;
    bool edit(const QModelIndex &index, EditTrigger trigger, QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void updateGeometries() override;
    void currentChanged(const QModelIndex &current, const QModelIndex &previous) override;
    void selectionChanged(const QItemSelection &selected, const QItemSelection &deselected) override;
    void closeEditor(QWidget *editor, QAbstractItemDelegate::EndEditHint hint) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void changeEvent(QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    void setMode(Mode mode);
    bool routeEdit(const QModelIndex &index, EditTrigger trigger, QEvent *event);
    FrozenView *overlayFor(const QModelIndex &index) const;
    void updateFrozen();
    void updateFrozenGeometry();
    void connectOverlayHeaders(FrozenView *overlay);
    void finishEditing(CellEditor::Move move);
    void moveAfterCommit(CellEditor::Move move);
    CellPosition jumpTarget(const CellPosition &from, int dRow, int dColumn) const;
    QRect rangeRect(const CellRange &range) const;
    QRect fillHandleRect() const;
    void autoFitRows();
    void updateHeaderFonts();
    /// The row header's width for the row numbers currently on screen.
    int rowHeaderWidth() const;
    void updateRowHeaderWidth();
    void updateSelectionPalette();
    QList<QPair<int, int>> computeRowSpills(int row) const;

    SheetModel *m_model = nullptr;
    CellDelegate *m_delegate;
    QPointer<CellEditor> m_editor;
    QPointer<QAbstractItemView> m_editorOwner;
    QPointer<FrozenView> m_frozenTop;
    QPointer<FrozenView> m_frozenLeft;
    QPointer<FrozenView> m_frozenCorner;
    Mode m_mode = Mode::Ready;
    int m_zoom = 100;
    QColor m_selectionColor;
    mutable QHash<int, QList<QPair<int, int>>> m_spillCache;
    bool m_updatingPalette = false;

    /**
     * Limits the scroll bars to the used range (plus a screenful), the current cell,
     * @p target and wherever the user has scrolled to, as Microsoft Excel does; the grid itself
     * keeps all rows and columns.
     */
    void limitScrollRanges(const QModelIndex &target = {});
    bool m_limitingScrollRanges = false;
    bool m_holdScrollRanges = false;
    bool m_applyingLayout = false;

    // Layout bookkeeping to reset sections when switching sheets
    QSet<int> m_sizedColumns;
    QSet<int> m_sizedRows;
    QSet<int> m_hiddenColumns;
    QSet<int> m_hiddenRows;

    // Header drag resizing, committed on mouse release
    QSet<int> m_pendingColumnResize;
    QSet<int> m_pendingRowResize;

    // Point mode (clicking cells while typing a formula)
    int m_pointInsertPosition = -1;
    int m_pointInsertLength = 0;
    CellPosition m_pointAnchor;

    // Fill handle dragging
    bool m_fillDragging = false;
    CellRange m_fillSource;
    CellRange m_fillTarget;

    // Copy marquee
    CellRange m_copyRange;
    QTimer m_marqueeTimer;
    int m_marqueeOffset = 0;
};

#endif // SHEETVIEW_H
