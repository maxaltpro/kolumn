/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "frozenview.h"

#include "celldelegate.h"
#include "cellpainter.h"
#include "core/sheet.h"
#include "sheetview.h"

#include <KColorUtils>

#include <QApplication>
#include <QHeaderView>
#include <QPainter>
#include <QScrollBar>
#include <QWheelEvent>

FrozenView::FrozenView(SheetView *main, Region region)
    : QTableView(main)
    , m_main(main)
    , m_region(region)
{
    setModel(main->model());
    setSelectionModel(main->selectionModel());
    setItemDelegate(main->itemDelegate());
    setShowGrid(false);
    setFrameShape(QFrame::NoFrame);
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setSelectionBehavior(QAbstractItemView::SelectItems);
    // AnyKeyPressed: typing on a frozen cell is routed here by the main grid.
    setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed | QAbstractItemView::AnyKeyPressed);
    setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setWordWrap(false);
    setAutoScroll(false);
    // Keyboard input always goes to the main grid; it routes edits back here.
    setFocusPolicy(Qt::NoFocus);
    viewport()->setFocusProxy(main);
    setCornerButtonEnabled(region == Region::Corner);
    if (region == Region::Corner) {
        SheetView::decorateSelectAllButton(this); // it covers the main grid's button
    }
    setContextMenuPolicy(Qt::NoContextMenu);
    setPalette(main->palette());

    for (QHeaderView *header : {horizontalHeader(), verticalHeader()}) {
        header->setSectionResizeMode(QHeaderView::Interactive);
        header->setHighlightSections(true);
        header->setSectionsClickable(true);
        header->setMinimumSectionSize(0);
        header->setContextMenuPolicy(Qt::CustomContextMenu);
        header->setFocusPolicy(Qt::NoFocus);
    }
    verticalHeader()->setDefaultAlignment(Qt::AlignCenter);
    // Scrolling: the top area follows horizontally, the left area vertically.
    if (region == Region::Top) {
        connect(main->horizontalScrollBar(), &QScrollBar::valueChanged, horizontalScrollBar(), &QScrollBar::setValue);
    } else if (region == Region::Left) {
        connect(main->verticalScrollBar(), &QScrollBar::valueChanged, verticalScrollBar(), &QScrollBar::setValue);
    }
    syncLayout();
}

void FrozenView::syncLayout()
{
    QHeaderView *h = horizontalHeader();
    QHeaderView *v = verticalHeader();
    const QHeaderView *mh = m_main->horizontalHeader();
    const QHeaderView *mv = m_main->verticalHeader();

    h->setFont(mh->font());
    v->setFont(mv->font());
    h->setPalette(mh->palette());
    v->setPalette(mv->palette());
    setPalette(m_main->palette());
    h->setVisible(mh->isVisible());
    v->setVisible(mv->isVisible());
    // Headers must line up exactly with the main grid.
    h->setFixedHeight(mh->height());
    v->setFixedWidth(mv->minimumWidth()); // set by SheetView::updateRowHeaderWidth()

    h->setDefaultSectionSize(mh->defaultSectionSize());
    v->setDefaultSectionSize(mv->defaultSectionSize());

    const QSet<int> columns = m_main->layoutColumns();
    const QSet<int> rows = m_main->layoutRows();
    for (int c : std::as_const(m_sizedColumns)) {
        if (!columns.contains(c)) {
            h->resizeSection(c, mh->defaultSectionSize());
            h->setSectionHidden(c, false);
        }
    }
    for (int r : std::as_const(m_sizedRows)) {
        if (!rows.contains(r)) {
            v->resizeSection(r, mv->defaultSectionSize());
            v->setSectionHidden(r, false);
        }
    }
    for (int c : columns) {
        h->setSectionHidden(c, mh->isSectionHidden(c));
        h->resizeSection(c, mh->sectionSize(c));
    }
    for (int r : rows) {
        v->setSectionHidden(r, mv->isSectionHidden(r));
        v->resizeSection(r, mv->sectionSize(r));
    }
    m_sizedColumns = columns;
    m_sizedRows = rows;

    clearSpans();
    if (Sheet *s = m_main->sheet()) {
        for (const CellRange &m : s->merges()) {
            setSpan(m.top, m.left, m.rowCount(), m.columnCount());
        }
    }
    horizontalScrollBar()->setValue(m_region == Region::Top ? m_main->horizontalScrollBar()->value() : 0);
    verticalScrollBar()->setValue(m_region == Region::Left ? m_main->verticalScrollBar()->value() : 0);
    viewport()->update();
}

void FrozenView::scrollTo(const QModelIndex &index, ScrollHint hint)
{
    // Scrolling is driven by the main grid only.
    Q_UNUSED(index)
    Q_UNUSED(hint)
}

bool FrozenView::startEdit(const QModelIndex &index, EditTrigger trigger, QEvent *event)
{
    return QTableView::edit(index, trigger, event);
}

bool FrozenView::edit(const QModelIndex &index, EditTrigger trigger, QEvent *event)
{
    // Double-click or F2 directly on a frozen cell.
    const bool started = QTableView::edit(index, trigger, event);
    if (started) {
        m_main->overlayEditStarted(trigger == AnyKeyPressed);
    }
    return started;
}

void FrozenView::commitEditor(QWidget *editor)
{
    commitData(editor);
    closeEditor(editor, QAbstractItemDelegate::NoHint);
}

void FrozenView::cancelEditor(QWidget *editor)
{
    closeEditor(editor, QAbstractItemDelegate::RevertModelCache);
}

void FrozenView::closeEditor(QWidget *editor, QAbstractItemDelegate::EndEditHint hint)
{
    if (hint == QAbstractItemDelegate::EditNextItem || hint == QAbstractItemDelegate::EditPreviousItem) {
        hint = QAbstractItemDelegate::NoHint;
    }
    QTableView::closeEditor(editor, hint);
    m_main->overlayEditorClosed();
}

void FrozenView::wheelEvent(QWheelEvent *event)
{
    // Wheel over a frozen area scrolls the sheet, as in Microsoft Excel.
    QApplication::sendEvent(m_main->viewport(), event);
}

void FrozenView::mousePressEvent(QMouseEvent *event)
{
    if (m_main->filterButtonPress(this, event)) {
        return;
    }
    QTableView::mousePressEvent(event);
}

void FrozenView::paintEvent(QPaintEvent *event)
{
    QPaintEvent cells(CellPainter::repaintRegion(event->region(), viewport()->rect()));
    QTableView::paintEvent(&cells);
    QPainter p(viewport());
    // Microsoft Excel's divider between the frozen and the scrolling part: halfway between
    // the scheme's view background and text, clearly stronger than the gridlines.
    p.setPen(QPen(KColorUtils::mix(palette().color(QPalette::Base), palette().color(QPalette::Text), 0.5), 1));
    const QRect area = viewport()->rect();
    if (m_region != Region::Left) {
        p.drawLine(area.left(), area.bottom(), area.right(), area.bottom());
    }
    if (m_region != Region::Top) {
        p.drawLine(area.right(), area.top(), area.right(), area.bottom());
    }
    // The parts of the active-range frame and copy marquee that fall into this area.
    auto rangeRect = [this](const CellRange &range) {
        if (!range.isValid()) {
            return QRect();
        }
        const QRect a = visualRect(model()->index(range.top, range.left));
        const QRect b = visualRect(model()->index(range.bottom, range.right));
        return a.united(b);
    };
    const QRect active = rangeRect(m_main->activeRange());
    if (!active.isNull()) {
        p.setPen(QPen(m_main->selectionColor(), 2));
        p.drawRect(active.adjusted(0, 0, -1, -1));
    }
    const QRect copied = rangeRect(m_main->copyRange());
    if (!copied.isNull()) {
        QPen ants(m_main->selectionColor(), 2, Qt::DashLine);
        p.setPen(ants);
        p.drawRect(copied.adjusted(0, 0, -1, -1));
    }
}
