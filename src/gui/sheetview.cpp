/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "sheetview.h"

#include "celldelegate.h"
#include "cellpainter.h"
#include "core/sheet.h"
#include "core/workbook.h"
#include "formulahint.h"
#include "frozenview.h"
#include "kolumnsettings.h"
#include "sheetmodel.h"

#include <KColorUtils>
#include <KLocalizedString>

#include <QAbstractButton>
#include <QApplication>
#include <QHeaderView>
#include <QKeyEvent>
#include <QPainter>
#include <QScopeGuard>
#include <QScrollBar>
#include <QStyle>
#include <QWheelEvent>

#include <cmath>

namespace
{
// Paints Microsoft Excel's Select All marker over QTableView's (private) corner button,
// letting clicks through to the button.
class SelectAllMarker : public QWidget
{
public:
    explicit SelectAllMarker(QAbstractButton *button)
        : QWidget(button)
        , m_button(button)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        button->installEventFilter(this);
        setGeometry(button->rect());
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == m_button) {
            switch (event->type()) {
            case QEvent::Resize:
                setGeometry(m_button->rect());
                break;
            case QEvent::Enter:
            case QEvent::Leave:
                update();
                break;
            default:
                break;
            }
        }
        return QWidget::eventFilter(watched, event);
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        // The scheme's colours, not the grid's palette: its Highlight is transparent (see
        // SheetView::updateSelectionPalette()). Muted like Microsoft Excel's, the accent colour on hover.
        const QPalette pal = QApplication::palette(m_button);
        p.setBrush(m_button->underMouse() && m_button->isEnabled() ? pal.color(QPalette::Highlight)
                                                                   : KColorUtils::mix(pal.color(QPalette::Button), pal.color(QPalette::ButtonText), 0.45));
        const QRectF r = QRectF(rect()).adjusted(0, 0, -3, -3);
        const qreal size = std::min(r.width(), r.height()) * 0.75; // large, like Microsoft Excel's
        const QPolygonF triangle({QPointF(r.right(), r.bottom() - size), QPointF(r.right(), r.bottom()), QPointF(r.right() - size, r.bottom())});
        p.drawPolygon(triangle);
    }

private:
    QAbstractButton *const m_button;
};
}

void SheetView::decorateSelectAllButton(QTableView *view)
{
    for (auto *button : view->findChildren<QAbstractButton *>(QString(), Qt::FindDirectChildrenOnly)) {
        button->setToolTip(i18nc("@info:tooltip", "Select All (Ctrl+A)"));
        button->setAccessibleName(i18nc("@action:button", "Select All"));
        button->setAttribute(Qt::WA_Hover);
        new SelectAllMarker(button);
    }
}

SheetView::SheetView(QWidget *parent)
    : QTableView(parent)
    , m_delegate(new CellDelegate(this))
{
    setItemDelegate(m_delegate);
    setShowGrid(false); // gridlines are drawn per cell so fills can hide them, as in Microsoft Excel
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setSelectionBehavior(QAbstractItemView::SelectItems);
    setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed | QAbstractItemView::AnyKeyPressed);
    setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    setCornerButtonEnabled(true);
    decorateSelectAllButton(this);
    setWordWrap(false);
    setTabKeyNavigation(false);
    setContextMenuPolicy(Qt::CustomContextMenu);
    setAccessibleName(QStringLiteral("Worksheet"));
    viewport()->setMouseTracking(true);

    // Scroll ranges follow the used range (see limitScrollRanges()).
    for (QScrollBar *bar : {horizontalScrollBar(), verticalScrollBar()}) {
        const Qt::Orientation orientation = bar == horizontalScrollBar() ? Qt::Horizontal : Qt::Vertical;
        connect(bar, &QAbstractSlider::actionTriggered, this, [this, bar, orientation](int action) {
            extendScrollRange(bar, orientation, action);
        });
        connect(bar, &QAbstractSlider::valueChanged, this, [this, bar] {
            if (bar == verticalScrollBar() && verticalHeader()->width() != rowHeaderWidth()) {
                updateGeometries(); // longer or shorter row numbers came into view
            }
            if (!bar->isSliderDown() && !m_holdScrollRanges) {
                limitScrollRanges(); // shrink back after scrolling back
            }
        });
        connect(bar, &QAbstractSlider::sliderReleased, this, [this] {
            limitScrollRanges();
        });
    }

    for (QHeaderView *header : {horizontalHeader(), verticalHeader()}) {
        header->setSectionResizeMode(QHeaderView::Interactive);
        header->setHighlightSections(true);
        header->setSectionsClickable(true);
        header->setMinimumSectionSize(0);
        header->setContextMenuPolicy(Qt::CustomContextMenu);
        header->viewport()->installEventFilter(this);
    }
    verticalHeader()->setDefaultAlignment(Qt::AlignCenter);

    connect(horizontalHeader(), &QHeaderView::sectionResized, this, [this](int logical) {
        if (!m_applyingLayout) {
            m_pendingColumnResize.insert(logical);
        }
    });
    connect(verticalHeader(), &QHeaderView::sectionResized, this, [this](int logical) {
        if (!m_applyingLayout) {
            m_pendingRowResize.insert(logical);
        }
    });
    for (QHeaderView *header : {horizontalHeader(), verticalHeader()}) {
        connect(header, &QWidget::customContextMenuRequested, this, [this, header](const QPoint &pos) {
            Q_EMIT headerContextMenuRequested(header->orientation(), header->logicalIndexAt(pos), header->mapToGlobal(pos));
        });
    }
    // Overlays follow main-header resizes (e.g. while dragging a border).
    connect(horizontalHeader(), &QHeaderView::sectionResized, this, [this](int logical, int, int size) {
        for (FrozenView *v : {m_frozenTop.data(), m_frozenLeft.data(), m_frozenCorner.data()}) {
            if (v && v->horizontalHeader()->sectionSize(logical) != size) {
                v->horizontalHeader()->resizeSection(logical, size);
            }
        }
        updateFrozenGeometry();
    });
    connect(verticalHeader(), &QHeaderView::sectionResized, this, [this](int logical, int, int size) {
        for (FrozenView *v : {m_frozenTop.data(), m_frozenLeft.data(), m_frozenCorner.data()}) {
            if (v && v->verticalHeader()->sectionSize(logical) != size) {
                v->verticalHeader()->resizeSection(logical, size);
            }
        }
        updateFrozenGeometry();
    });
    connect(horizontalHeader(), &QHeaderView::sectionHandleDoubleClicked, this, [this](int logical) {
        QList<int> columns = {logical};
        for (const CellRange &r : selectedRanges()) {
            if (r.rowCount() == SheetLimits::MaxRows && r.left <= logical && logical <= r.right) {
                columns.clear();
                for (int c = r.left; c <= r.right; ++c) {
                    columns.append(c);
                }
            }
        }
        Q_EMIT autoFitColumnsRequested(columns);
    });

    updateSelectionPalette();

    m_marqueeTimer.setInterval(120);
    connect(&m_marqueeTimer, &QTimer::timeout, this, [this] {
        m_marqueeOffset = (m_marqueeOffset + 1) % 8;
        viewport()->update(rangeRect(m_copyRange).adjusted(-3, -3, 3, 3));
    });
}

void SheetView::setSheetModel(SheetModel *model)
{
    m_model = model;
    setModel(model);
    updateHeaderFonts();
    applyLayout();
    // Data entered at the edge of the used range makes room to scroll on.
    connect(model, &QAbstractItemModel::dataChanged, this, [this] {
        limitScrollRanges();
    });
    limitScrollRanges();
}

void SheetView::updateGeometries()
{
    updateRowHeaderWidth();
    QTableView::updateGeometries(); // sets the scroll bars to the whole sheet
    limitScrollRanges();
    updateFrozenGeometry(); // the viewport moves when the row header changes width
}

void SheetView::limitScrollRanges(const QModelIndex &target)
{
    if (!model() || m_limitingScrollRanges) {
        return;
    }
    m_limitingScrollRanges = true;
    const Sheet *s = sheet();
    const CellRange used = s ? s->usedRange() : CellRange();
    const QModelIndex current = currentIndex();
    const auto limit = [](QScrollBar *bar, const QHeaderView *header, std::initializer_list<int> sections, int viewportSize) {
        int last = -1;
        for (int section : sections) {
            last = std::max(last, section);
        }
        const int end = last >= 0 ? header->sectionPosition(last) + header->sectionSize(last) : 0;
        // The used range plus a screenful of empty cells (at least one screenful on an empty sheet).
        int maximum = std::max(end, viewportSize);
        maximum = std::max(maximum, bar->value()); // wherever the user scrolled to
        if (bar->isSliderDown()) {
            maximum = std::max(maximum, bar->maximum()); // don't move the handle under the mouse
        }
        maximum = std::min(maximum, std::max(0, header->length() - viewportSize));
        if (bar->maximum() != maximum) {
            bar->setRange(0, maximum);
        }
    };
    limit(horizontalScrollBar(),
          horizontalHeader(),
          {used.isValid() ? used.right : -1, current.isValid() ? current.column() : -1, target.isValid() ? target.column() : -1},
          viewport()->width());
    limit(verticalScrollBar(),
          verticalHeader(),
          {used.isValid() ? used.bottom : -1, current.isValid() ? current.row() : -1, target.isValid() ? target.row() : -1},
          viewport()->height());
    m_limitingScrollRanges = false;
}

void SheetView::extendScrollRange(QScrollBar *source, Qt::Orientation orientation, int action)
{
    const int step = action == QAbstractSlider::SliderSingleStepAdd ? source->singleStep()
        : action == QAbstractSlider::SliderPageStepAdd              ? source->pageStep()
                                                                    : 0;
    // Called from actionTriggered: value() is still the old position, sliderPosition() already
    // clamped to the old end. Extend the range and move on by the full step.
    if (step <= 0 || source->value() + step <= source->maximum()) {
        return;
    }
    QScrollBar *bar = orientation == Qt::Horizontal ? horizontalScrollBar() : verticalScrollBar();
    const QHeaderView *header = orientation == Qt::Horizontal ? horizontalHeader() : verticalHeader();
    const int viewportSize = orientation == Qt::Horizontal ? viewport()->width() : viewport()->height();
    bar->setMaximum(std::min(source->value() + step, std::max(0, header->length() - viewportSize)));
    source->setSliderPosition(std::min(source->value() + step, source->maximum())); // a mirror follows the grid's range
}

Sheet *SheetView::sheet() const
{
    return m_model ? m_model->sheet() : nullptr;
}

Workbook *SheetView::workbook() const
{
    return m_model ? m_model->workbook() : nullptr;
}

double SheetView::pixelsPerPoint() const
{
    return logicalDpiY() / 72.0 * m_zoom / 100.0;
}

void SheetView::setZoom(int percent)
{
    percent = std::clamp(percent, 10, 400);
    if (percent == m_zoom) {
        return;
    }
    const CellPosition current = currentCell();
    m_zoom = percent;
    if (sheet()) {
        sheet()->setZoom(percent);
    }
    updateHeaderFonts();
    applyLayout();
    if (current.isValid()) {
        scrollTo(model()->index(current.row, current.column));
    }
    Q_EMIT zoomChanged(percent);
}

void SheetView::updateSelectionPalette()
{
    // QTableView lets the style paint a solid selection background before the
    // delegate runs; Microsoft Excel shows a light wash instead, which the delegate paints.
    // Keep the real colour for our own painting and hide the style's.
    // Only the Highlight role is overridden, so every other role keeps following the
    // colour scheme (a full palette copy would pin all of them).
    m_updatingPalette = true;
    const QPalette scheme = QApplication::palette(this);
    m_selectionColor = scheme.color(QPalette::Highlight);
    QPalette headerPalette; // the headers are children: give them back the real highlight
    QPalette viewPalette;
    for (const auto group : {QPalette::Active, QPalette::Inactive, QPalette::Disabled}) {
        headerPalette.setColor(group, QPalette::Highlight, scheme.color(group, QPalette::Highlight));
        viewPalette.setColor(group, QPalette::Highlight, Qt::transparent);
    }
    for (QHeaderView *header : {horizontalHeader(), verticalHeader()}) {
        header->setPalette(headerPalette);
    }
    setPalette(viewPalette);
    m_updatingPalette = false;
    for (FrozenView *v : {m_frozenTop.data(), m_frozenLeft.data(), m_frozenCorner.data()}) {
        if (v) {
            v->syncLayout();
        }
    }
}

void SheetView::updateHeaderFonts()
{
    QFont font = QApplication::font();
    font.setPointSizeF(font.pointSizeF() * m_zoom / 100.0);
    horizontalHeader()->setFont(font);
    verticalHeader()->setFont(font);
    updateGeometries();
}

int SheetView::rowHeaderWidth() const
{
    const QHeaderView *header = verticalHeader();
    int last = header->logicalIndexAt(viewport()->height() - 1);
    if (last < 0) {
        last = header->count() - 1;
    }
    // Wide enough for the row numbers on screen (at least three digits), growing as
    // longer numbers scroll into view, like Microsoft Excel's.
    const int digits = std::max(3, int(QString::number(last + 1).size()));
    const QFontMetrics fm(header->font());
    const int margin = style()->pixelMetric(QStyle::PM_HeaderMargin, nullptr, header);
    return fm.horizontalAdvance(QString(digits, QLatin1Char('0'))) + 2 * margin + 2;
}

void SheetView::updateRowHeaderWidth()
{
    QHeaderView *header = verticalHeader();
    const int width = rowHeaderWidth();
    if (header->minimumWidth() == width && header->maximumWidth() == width) {
        return;
    }
    header->setFixedWidth(width);
    for (FrozenView *v : {m_frozenTop.data(), m_frozenLeft.data(), m_frozenCorner.data()}) {
        if (v) {
            v->verticalHeader()->setFixedWidth(width);
        }
    }
}

void SheetView::applyLayout()
{
    Sheet *s = sheet();
    if (!s) {
        return;
    }
    m_applyingLayout = true;
    const double ppp = pixelsPerPoint();
    auto px = [ppp](double points) {
        return std::max(0, int(std::lround(points * ppp)));
    };

    QHeaderView *h = horizontalHeader();
    QHeaderView *v = verticalHeader();
    const int defaultWidth = px(s->defaultColumnWidth());
    const int defaultHeight = px(s->defaultRowHeight());
    h->setDefaultSectionSize(defaultWidth);
    v->setDefaultSectionSize(defaultHeight);

    for (int c : std::as_const(m_sizedColumns)) {
        h->resizeSection(c, defaultWidth);
    }
    for (int r : std::as_const(m_sizedRows)) {
        v->resizeSection(r, defaultHeight);
    }
    for (int c : std::as_const(m_hiddenColumns)) {
        h->setSectionHidden(c, false);
    }
    for (int r : std::as_const(m_hiddenRows)) {
        v->setSectionHidden(r, false);
    }
    m_sizedColumns.clear();
    m_sizedRows.clear();

    for (auto it = s->columnWidths().cbegin(); it != s->columnWidths().cend(); ++it) {
        h->resizeSection(it.key(), px(it.value()));
        m_sizedColumns.insert(it.key());
    }
    for (auto it = s->rowHeights().cbegin(); it != s->rowHeights().cend(); ++it) {
        v->resizeSection(it.key(), px(it.value()));
        m_sizedRows.insert(it.key());
    }
    m_hiddenColumns = s->hiddenColumns();
    m_hiddenRows = s->hiddenRows();
    for (int c : std::as_const(m_hiddenColumns)) {
        h->setSectionHidden(c, true);
    }
    for (int r : std::as_const(m_hiddenRows)) {
        v->setSectionHidden(r, true);
    }

    clearSpans();
    for (const CellRange &m : s->merges()) {
        setSpan(m.top, m.left, m.rowCount(), m.columnCount());
    }
    autoFitRows();

    h->setVisible(s->showHeadings());
    v->setVisible(s->showHeadings());
    m_applyingLayout = false;
    updateFrozen();
    viewport()->update();
}

void SheetView::autoFitRows()
{
    // Rows without an explicit height grow to fit larger fonts and wrapped text,
    // like Microsoft Excel's automatic row height.
    Sheet *s = sheet();
    if (!s || !m_model || s->cells().size() > 200000) {
        return;
    }
    const double ppp = pixelsPerPoint();
    const int defaultHeight = int(std::lround(s->defaultRowHeight() * ppp));
    QHash<int, int> required;
    for (auto it = s->cells().cbegin(); it != s->cells().cend(); ++it) {
        const CellPosition pos = Sheet::positionFromKey(it.key());
        if (s->hasCustomRowHeight(pos.row)) {
            continue;
        }
        const CellFormat &f = workbook()->format(it.value().styleId);
        const bool hasLines = it.value().value.isText() && it.value().value.asText().contains(u'\n');
        if (f.fontSize <= 0 && !f.wrapText && !hasLines && f.fontFamily.isEmpty()) {
            continue;
        }
        QFont font = m_model->cellFont(pos.row, pos.column);
        font.setPointSizeF(font.pointSizeF() * m_zoom / 100.0);
        const QFontMetrics fm(font);
        int height = fm.height() + 4;
        if ((f.wrapText || hasLines) && it.value().hasContent()) {
            const int width = std::max(10, columnWidth(pos.column) - 6);
            const QString text = m_model->data(m_model->index(pos.row, pos.column), Qt::DisplayRole).toString();
            height = fm.boundingRect(QRect(0, 0, width, 100000), Qt::TextWordWrap, text).height() + 4;
        }
        if (height > defaultHeight) {
            required[pos.row] = std::max(required.value(pos.row), height);
        }
    }
    for (auto it = required.cbegin(); it != required.cend(); ++it) {
        verticalHeader()->resizeSection(it.key(), it.value());
        m_sizedRows.insert(it.key());
    }
}

CellPosition SheetView::currentCell() const
{
    const QModelIndex idx = currentIndex();
    return idx.isValid() ? CellPosition(idx.row(), idx.column()) : CellPosition(0, 0);
}

void SheetView::setCurrentCell(const CellPosition &pos)
{
    if (!pos.isValid() || !model()) {
        return;
    }
    const QModelIndex idx = model()->index(pos.row, pos.column);
    selectionModel()->setCurrentIndex(idx, QItemSelectionModel::ClearAndSelect);
    scrollTo(idx);
}

void SheetView::selectRange(const CellRange &range)
{
    if (!range.isValid() || !model()) {
        return;
    }
    const QItemSelection selection(model()->index(range.top, range.left), model()->index(range.bottom, range.right));
    selectionModel()->setCurrentIndex(model()->index(range.top, range.left), QItemSelectionModel::NoUpdate);
    selectionModel()->select(selection, QItemSelectionModel::ClearAndSelect);
    scrollTo(model()->index(range.top, range.left));
}

QList<CellRange> SheetView::selectedRanges() const
{
    QList<CellRange> ranges;
    if (!selectionModel()) {
        return ranges;
    }
    for (const QItemSelectionRange &r : selectionModel()->selection()) {
        ranges.append(CellRange(r.top(), r.left(), r.bottom(), r.right()));
    }
    if (ranges.isEmpty()) {
        ranges.append(CellRange(currentCell()));
    }
    return ranges;
}

CellRange SheetView::activeRange() const
{
    const CellPosition current = currentCell();
    if (selectionModel()) {
        const QItemSelection selection = selectionModel()->selection();
        for (auto it = selection.crbegin(); it != selection.crend(); ++it) {
            const CellRange r(it->top(), it->left(), it->bottom(), it->right());
            if (r.contains(current)) {
                return r;
            }
        }
    }
    const CellRange merge = sheet() ? sheet()->mergeAt(current.row, current.column) : CellRange();
    return merge.isValid() ? merge : CellRange(current);
}

void SheetView::setMode(Mode mode)
{
    if (m_mode != mode) {
        m_mode = mode;
        Q_EMIT modeChanged(mode);
    }
}

bool SheetView::edit(const QModelIndex &index, EditTrigger trigger, QEvent *event)
{
    m_delegate->setReplaceContent(trigger == AnyKeyPressed);
    return routeEdit(index, trigger, event);
}

FrozenView *SheetView::overlayFor(const QModelIndex &index) const
{
    const Sheet *s = sheet();
    if (!s || !index.isValid()) {
        return nullptr;
    }
    const bool inRows = index.row() < s->frozenRows();
    const bool inColumns = index.column() < s->frozenColumns();
    if (inRows && inColumns) {
        return m_frozenCorner;
    }
    if (inRows) {
        return m_frozenTop;
    }
    if (inColumns) {
        return m_frozenLeft;
    }
    return nullptr;
}

bool SheetView::routeEdit(const QModelIndex &index, EditTrigger trigger, QEvent *event)
{
    // Frozen cells are edited in the overlay that shows them; otherwise the
    // editor would be hidden underneath it.
    FrozenView *overlay = overlayFor(index);
    const bool started = overlay ? overlay->startEdit(index, trigger, event) : QTableView::edit(index, trigger, event);
    if (started && m_editor) {
        setMode(m_delegate->replaceContent() ? Mode::Enter : Mode::Edit);
    }
    return started;
}

void SheetView::overlayEditStarted(bool replace)
{
    m_delegate->setReplaceContent(replace);
    if (m_editor) {
        setMode(replace ? Mode::Enter : Mode::Edit);
    }
}

void SheetView::overlayEditorClosed()
{
    m_editor = nullptr;
    m_editorOwner = nullptr;
    m_pointInsertPosition = -1;
    setMode(Mode::Ready);
    setFocus();
    viewport()->update();
}

QSet<int> SheetView::layoutColumns() const
{
    return m_sizedColumns + m_hiddenColumns;
}

QSet<int> SheetView::layoutRows() const
{
    return m_sizedRows + m_hiddenRows;
}

void SheetView::updateFrozen()
{
    const Sheet *s = sheet();
    const int rows = s ? s->frozenRows() : 0;
    const int columns = s ? s->frozenColumns() : 0;
    auto ensure = [this](QPointer<FrozenView> &view, bool wanted, FrozenView::Region region) {
        if (wanted && !view) {
            view = new FrozenView(this, region);
            connectOverlayHeaders(view);
            view->show();
        } else if (!wanted && view) {
            delete view;
        }
        if (view) {
            view->syncLayout();
        }
    };
    ensure(m_frozenTop, rows > 0, FrozenView::Region::Top);
    ensure(m_frozenLeft, columns > 0, FrozenView::Region::Left);
    ensure(m_frozenCorner, rows > 0 && columns > 0, FrozenView::Region::Corner);
    updateFrozenGeometry();
}

void SheetView::updateFrozenGeometry()
{
    const Sheet *s = sheet();
    if (!s || (!m_frozenTop && !m_frozenLeft)) {
        return;
    }
    const int frame = frameWidth();
    const QRect vp = viewport()->geometry();
    const int frozenHeight = s->frozenRows() > 0 ? verticalHeader()->sectionPosition(s->frozenRows()) : 0;
    const int frozenWidth = s->frozenColumns() > 0 ? horizontalHeader()->sectionPosition(s->frozenColumns()) : 0;
    if (m_frozenTop) {
        m_frozenTop->setGeometry(frame, frame, vp.right() - frame + 1, vp.top() - frame + frozenHeight);
        m_frozenTop->raise();
    }
    if (m_frozenLeft) {
        m_frozenLeft->setGeometry(frame, frame, vp.left() - frame + frozenWidth, vp.bottom() - frame + 1);
        m_frozenLeft->raise();
    }
    if (m_frozenCorner) {
        m_frozenCorner->setGeometry(frame, frame, vp.left() - frame + frozenWidth, vp.top() - frame + frozenHeight);
        m_frozenCorner->raise();
    }
}

void SheetView::connectOverlayHeaders(FrozenView *overlay)
{
    for (QHeaderView *header : {overlay->horizontalHeader(), overlay->verticalHeader()}) {
        const Qt::Orientation orientation = header->orientation();
        QHeaderView *mainHeader = orientation == Qt::Horizontal ? horizontalHeader() : verticalHeader();
        header->viewport()->installEventFilter(this);
        // Resizing in an overlay header resizes the column/row everywhere.
        connect(header, &QHeaderView::sectionResized, this, [this, mainHeader](int logical, int, int newSize) {
            if (!m_applyingLayout && mainHeader->sectionSize(logical) != newSize) {
                mainHeader->resizeSection(logical, newSize);
            }
        });
        connect(header, &QWidget::customContextMenuRequested, this, [this, header, orientation](const QPoint &pos) {
            Q_EMIT headerContextMenuRequested(orientation, header->logicalIndexAt(pos), header->mapToGlobal(pos));
        });
        if (orientation == Qt::Horizontal) {
            connect(header, &QHeaderView::sectionHandleDoubleClicked, this, [this](int logical) {
                Q_EMIT autoFitColumnsRequested({logical});
            });
        }
    }
}

void SheetView::scrollTo(const QModelIndex &index, ScrollHint hint)
{
    limitScrollRanges(index); // make room to scroll to it
    // Frozen panes scroll and restore below; shrink the ranges only once that's settled.
    m_holdScrollRanges = true;
    const auto release = qScopeGuard([this, index] {
        m_holdScrollRanges = false;
        limitScrollRanges(index);
    });
    const Sheet *s = sheet();
    if (!s || (s->frozenRows() == 0 && s->frozenColumns() == 0) || !index.isValid()) {
        QTableView::scrollTo(index, hint);
        return;
    }
    // Cells in a frozen area are always visible: don't scroll in that direction.
    const int vertical = verticalScrollBar()->value();
    const int horizontal = horizontalScrollBar()->value();
    QTableView::scrollTo(index, hint);
    if (index.row() < s->frozenRows()) {
        verticalScrollBar()->setValue(vertical);
    } else {
        // Keep scrollable cells out from under the frozen rows.
        const int frozenHeight = verticalHeader()->sectionPosition(s->frozenRows());
        const int top = rowViewportPosition(index.row());
        if (top < frozenHeight) {
            verticalScrollBar()->setValue(verticalScrollBar()->value() - (frozenHeight - top));
        }
    }
    if (index.column() < s->frozenColumns()) {
        horizontalScrollBar()->setValue(horizontal);
    } else {
        const int frozenWidth = horizontalHeader()->sectionPosition(s->frozenColumns());
        const int left = columnViewportPosition(index.column());
        if (left < frozenWidth) {
            horizontalScrollBar()->setValue(horizontalScrollBar()->value() - (frozenWidth - left));
        }
    }
}

void SheetView::resizeEvent(QResizeEvent *event)
{
    QTableView::resizeEvent(event);
    updateFrozenGeometry();
}

void SheetView::registerEditor(CellEditor *editor)
{
    m_editor = editor;
    // The view whose viewport holds the editor (main grid or a frozen overlay).
    m_editorOwner = editor->parentWidget() ? qobject_cast<QAbstractItemView *>(editor->parentWidget()->parentWidget()) : nullptr;
    m_pointInsertPosition = -1;
    m_pointInsertLength = 0;
    connect(editor, &CellEditor::commitRequested, this, &SheetView::finishEditing);
    connect(editor, &CellEditor::cancelRequested, this, &SheetView::cancelEditing);
    connect(editor, &QLineEdit::textChanged, this, [this](const QString &text) {
        Q_EMIT editorTextChanged(text);
    });
    auto updatePoint = [this] {
        if (!m_editor) {
            return;
        }
        const bool pointing = FormulaHint::expectsReference(m_editor->text(), m_editor->cursorPosition())
            || (m_pointInsertPosition >= 0 && m_editor->cursorPosition() == m_pointInsertPosition + m_pointInsertLength);
        if (pointing) {
            setMode(Mode::Point);
        } else {
            setMode(m_editor->isEnterMode() ? Mode::Enter : Mode::Edit);
        }
    };
    connect(editor, &QLineEdit::textEdited, this, [this, updatePoint] {
        m_pointInsertPosition = -1;
        updatePoint();
    });
    connect(editor, &QLineEdit::cursorPositionChanged, this, updatePoint);
}

void SheetView::startEditing(bool replace, const QString &initialText)
{
    if (m_editor) {
        return;
    }
    m_delegate->setReplaceContent(replace);
    routeEdit(currentIndex(), AllEditTriggers, nullptr);
    if (m_editor) {
        if (!initialText.isEmpty()) {
            m_editor->setText(initialText);
        }
        m_editor->setEnterMode(replace);
        setMode(replace ? Mode::Enter : Mode::Edit);
    }
}

void SheetView::commitEditing()
{
    if (!m_editor) {
        return;
    }
    CellEditor *editor = m_editor;
    if (auto *overlay = qobject_cast<FrozenView *>(m_editorOwner.data())) {
        overlay->commitEditor(editor);
        return;
    }
    commitData(editor);
    closeEditor(editor, QAbstractItemDelegate::NoHint);
}

void SheetView::cancelEditing()
{
    if (!m_editor) {
        return;
    }
    if (auto *overlay = qobject_cast<FrozenView *>(m_editorOwner.data())) {
        overlay->cancelEditor(m_editor);
        return;
    }
    closeEditor(m_editor, QAbstractItemDelegate::RevertModelCache);
}

void SheetView::closeEditor(QWidget *editor, QAbstractItemDelegate::EndEditHint hint)
{
    // Moving is done by finishEditing(); suppress QAbstractItemView's own navigation hints.
    if (hint == QAbstractItemDelegate::EditNextItem || hint == QAbstractItemDelegate::EditPreviousItem) {
        hint = QAbstractItemDelegate::NoHint;
    }
    QTableView::closeEditor(editor, hint);
    m_editor = nullptr;
    m_editorOwner = nullptr;
    m_pointInsertPosition = -1;
    setMode(Mode::Ready);
    setFocus();
    viewport()->update();
}

void SheetView::finishEditing(CellEditor::Move move)
{
    if (!m_editor) {
        return;
    }
    CellEditor *editor = m_editor;
    auto *overlay = qobject_cast<FrozenView *>(m_editorOwner.data());
    if (move == CellEditor::Move::FillSelection) {
        const QString text = editor->text();
        if (overlay) {
            overlay->cancelEditor(editor);
        } else {
            QTableView::closeEditor(editor, QAbstractItemDelegate::NoHint);
            m_editor = nullptr;
            setMode(Mode::Ready);
            setFocus();
        }
        Q_EMIT fillSelectionRequested(text);
        return;
    }
    commitEditing();
    moveAfterCommit(move);
}

void SheetView::moveAfterCommit(CellEditor::Move move)
{
    if (move == CellEditor::Move::Down && !KolumnSettings::moveAfterEnter()) {
        return;
    }
    if (move == CellEditor::Move::Down) {
        switch (KolumnSettings::moveAfterEnterDirection()) {
        case KolumnSettings::EnumMoveAfterEnterDirection::Right:
            move = CellEditor::Move::Right;
            break;
        case KolumnSettings::EnumMoveAfterEnterDirection::Up:
            move = CellEditor::Move::Up;
            break;
        case KolumnSettings::EnumMoveAfterEnterDirection::Left:
            move = CellEditor::Move::Left;
            break;
        default:
            break;
        }
    }
    CellPosition pos = currentCell();
    // Step out of merged areas.
    const CellRange merge = sheet() ? sheet()->mergeAt(pos.row, pos.column) : CellRange();
    switch (move) {
    case CellEditor::Move::Down:
        pos.row = (merge.isValid() ? merge.bottom : pos.row) + 1;
        break;
    case CellEditor::Move::Up:
        pos.row = (merge.isValid() ? merge.top : pos.row) - 1;
        break;
    case CellEditor::Move::Right:
        pos.column = (merge.isValid() ? merge.right : pos.column) + 1;
        break;
    case CellEditor::Move::Left:
        pos.column = (merge.isValid() ? merge.left : pos.column) - 1;
        break;
    default:
        return;
    }
    pos.row = std::clamp(pos.row, 0, SheetLimits::MaxRows - 1);
    pos.column = std::clamp(pos.column, 0, SheetLimits::MaxColumns - 1);
    setCurrentCell(pos);
}

void SheetView::keyPressEvent(QKeyEvent *event)
{
    const Qt::KeyboardModifiers mods = event->modifiers();
    switch (event->key()) {
    case Qt::Key_Delete:
        Q_EMIT deleteRequested();
        return;
    case Qt::Key_Backspace:
        startEditing(true);
        return;
    case Qt::Key_Down:
        // Alt+Down on a filter header opens its drop-down, as in Microsoft Excel.
        if (mods == Qt::AltModifier && sheet() && sheet()->autoFilter().isValid()) {
            const CellRange &range = sheet()->autoFilter().range;
            const QModelIndex current = currentIndex();
            if (current.row() == range.top && current.column() >= range.left && current.column() <= range.right) {
                QAbstractItemView *view = overlayFor(current) ? static_cast<QAbstractItemView *>(overlayFor(current)) : this;
                const QRect cell = view->visualRect(current);
                Q_EMIT filterMenuRequested(current.row(), current.column(), QRect(view->viewport()->mapToGlobal(cell.topLeft()), cell.size()));
                return;
            }
        }
        break;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        moveAfterCommit((mods & Qt::ShiftModifier) ? CellEditor::Move::Up : CellEditor::Move::Down);
        return;
    case Qt::Key_Tab:
        moveAfterCommit(CellEditor::Move::Right);
        return;
    case Qt::Key_Backtab:
        moveAfterCommit(CellEditor::Move::Left);
        return;
    case Qt::Key_PageUp:
    case Qt::Key_PageDown:
        if (mods & Qt::ControlModifier) {
            Q_EMIT sheetSwitchRequested(event->key() == Qt::Key_PageUp ? -1 : 1);
            return;
        }
        break;
    case Qt::Key_Escape:
        setCopyRange(CellRange());
        return;
    case Qt::Key_Space:
        if (mods == Qt::ControlModifier) {
            const CellRange r = activeRange();
            selectRange(CellRange(0, r.left, SheetLimits::MaxRows - 1, r.right));
            return;
        }
        if (mods == Qt::ShiftModifier) {
            const CellRange r = activeRange();
            selectRange(CellRange(r.top, 0, r.bottom, SheetLimits::MaxColumns - 1));
            return;
        }
        break;
    default:
        break;
    }
    QTableView::keyPressEvent(event);
}

CellPosition SheetView::jumpTarget(const CellPosition &from, int dRow, int dColumn) const
{
    Sheet *s = sheet();
    auto inGrid = [](int r, int c) {
        return r >= 0 && c >= 0 && r < SheetLimits::MaxRows && c < SheetLimits::MaxColumns;
    };
    auto filled = [s](int r, int c) {
        const Cell *cell = s->cell(r, c);
        return cell && cell->hasContent();
    };
    const CellRange used = s->usedRange();
    int r = from.row;
    int c = from.column;
    if (!inGrid(r + dRow, c + dColumn)) {
        return from;
    }
    if (filled(r, c) && filled(r + dRow, c + dColumn)) {
        while (inGrid(r + dRow, c + dColumn) && filled(r + dRow, c + dColumn)) {
            r += dRow;
            c += dColumn;
        }
        return {r, c};
    }
    r += dRow;
    c += dColumn;
    while (inGrid(r, c) && !filled(r, c)) {
        const bool beyond =
            !used.isValid() || (dRow > 0 && r > used.bottom) || (dRow < 0 && r < used.top) || (dColumn > 0 && c > used.right) || (dColumn < 0 && c < used.left);
        if (beyond) {
            if (dRow > 0) {
                r = SheetLimits::MaxRows - 1;
            } else if (dRow < 0) {
                r = 0;
            } else if (dColumn > 0) {
                c = SheetLimits::MaxColumns - 1;
            } else {
                c = 0;
            }
            return {r, c};
        }
        r += dRow;
        c += dColumn;
    }
    return {std::clamp(r, 0, SheetLimits::MaxRows - 1), std::clamp(c, 0, SheetLimits::MaxColumns - 1)};
}

QModelIndex SheetView::moveCursor(CursorAction action, Qt::KeyboardModifiers modifiers)
{
    if (!sheet()) {
        return QTableView::moveCursor(action, modifiers);
    }
    const CellPosition current = currentCell();
    if (modifiers & Qt::ControlModifier) {
        CellPosition target = current;
        switch (action) {
        case MoveUp:
            target = jumpTarget(current, -1, 0);
            break;
        case MoveDown:
            target = jumpTarget(current, 1, 0);
            break;
        case MoveLeft:
            target = jumpTarget(current, 0, -1);
            break;
        case MoveRight:
            target = jumpTarget(current, 0, 1);
            break;
        case MoveHome:
            target = CellPosition(0, 0);
            break;
        case MoveEnd: {
            const CellRange used = sheet()->usedRange();
            target = used.isValid() ? CellPosition(used.bottom, used.right) : CellPosition(0, 0);
            break;
        }
        default:
            return QTableView::moveCursor(action, modifiers);
        }
        return model()->index(target.row, target.column);
    }
    return QTableView::moveCursor(action, modifiers);
}

QRect SheetView::rangeRect(const CellRange &range) const
{
    if (!range.isValid() || !model()) {
        return QRect();
    }
    const QRect a = visualRect(model()->index(range.top, range.left));
    const QRect b = visualRect(model()->index(range.bottom, range.right));
    return a.united(b);
}

QRect SheetView::fillHandleRect() const
{
    const QRect r = rangeRect(activeRange());
    if (r.isNull()) {
        return QRect();
    }
    return QRect(r.right() - 3, r.bottom() - 3, 7, 7);
}

QList<QPair<int, int>> SheetView::computeRowSpills(int row) const
{
    QList<QPair<int, int>> spills;
    Sheet *s = sheet();
    if (!s || !m_model) {
        return spills;
    }
    const int firstVisible = std::max(0, columnAt(0));
    int lastVisible = columnAt(viewport()->width() - 1);
    if (lastVisible < 0) {
        lastVisible = SheetLimits::MaxColumns - 1;
    }
    // Look a little to the left so text from scrolled-away cells still spills into view.
    const int from = std::max(0, firstVisible - 64);
    QMap<int, const Cell *> cells;
    s->forEachCellIn(CellRange(row, from, row, std::min(SheetLimits::MaxColumns - 1, lastVisible + 1)), [&](int, int column, const Cell &cell) {
        cells.insert(column, &cell);
    });
    for (auto it = cells.cbegin(); it != cells.cend(); ++it) {
        const int column = it.key();
        const Cell *cell = it.value();
        if (!cell->hasContent() || m_model->showFormulas() || s->mergeAt(row, column).isValid()) {
            continue;
        }
        const Value &v = cell->value;
        if (!v.isText()) {
            continue; // numbers show "####" instead of spilling
        }
        const CellFormat &f = workbook()->format(cell->styleId);
        if (f.wrapText || f.shrinkToFit || f.rotation != 0
            || (f.horizontalAlignment != CellFormat::HorizontalAlignment::General && f.horizontalAlignment != CellFormat::HorizontalAlignment::Left)) {
            continue;
        }
        QFont font = m_model->cellFont(row, column);
        font.setPointSizeF(font.pointSizeF() * m_zoom / 100.0);
        const QString text = m_model->data(m_model->index(row, column), Qt::DisplayRole).toString();
        const double needed = QFontMetricsF(font).horizontalAdvance(text) + 6 + f.indent * 9.0 * pixelsPerPoint();
        double available = columnWidth(column);
        if (needed <= available) {
            continue;
        }
        const auto next = std::next(it);
        const int limit = next != cells.cend() ? next.key() - 1 : SheetLimits::MaxColumns - 1;
        int end = column;
        while (available < needed && end < limit) {
            const int c = end + 1;
            if (s->mergeAt(row, c).isValid() || workbook()->cellFormat(s, row, c).fillColor.isValid()) {
                break;
            }
            available += columnWidth(c);
            end = c;
        }
        if (end > column) {
            spills.append({column, end});
        }
    }
    return spills;
}

QPair<int, int> SheetView::spillAt(int row, int column) const
{
    auto it = m_spillCache.constFind(row);
    if (it == m_spillCache.constEnd()) {
        it = m_spillCache.insert(row, computeRowSpills(row));
    }
    for (const auto &spill : it.value()) {
        if (column >= spill.first && column <= spill.second) {
            return spill;
        }
    }
    return {-1, -1};
}

void SheetView::paintEvent(QPaintEvent *event)
{
    m_spillCache.clear();
    QPaintEvent cells(CellPainter::repaintRegion(event->region(), viewport()->rect()));
    QTableView::paintEvent(&cells);
    if (!model()) {
        return;
    }
    QPainter p(viewport());
    const QColor highlight = m_selectionColor;

    // Active range frame and fill handle.
    const QRect active = rangeRect(activeRange());
    if (!active.isNull()) {
        p.setPen(QPen(highlight, 2));
        p.setBrush(Qt::NoBrush);
        p.drawRect(active.adjusted(0, 0, -1, -1));
        if (!m_editor) {
            const QRect handle = fillHandleRect();
            p.fillRect(handle, palette().color(QPalette::Base));
            p.fillRect(handle.adjusted(1, 1, -1, -1), highlight);
        }
    }

    // Fill handle drag preview.
    if (m_fillDragging && m_fillTarget.isValid()) {
        QPen pen(palette().color(QPalette::Text), 1, Qt::DashLine);
        p.setPen(pen);
        p.drawRect(rangeRect(m_fillTarget).adjusted(0, 0, -1, -1));
    }

    // Copy marquee ("marching ants").
    if (m_copyRange.isValid()) {
        const QRect r = rangeRect(m_copyRange).adjusted(0, 0, -1, -1);
        QPen back(palette().color(QPalette::Base), 2);
        p.setPen(back);
        p.drawRect(r);
        QPen ants(highlight, 2, Qt::CustomDashLine);
        ants.setDashPattern({2, 2});
        ants.setDashOffset(m_marqueeOffset);
        p.setPen(ants);
        p.drawRect(r);
    }

    // Reference being inserted in point mode.
    if (m_editor && m_pointInsertPosition >= 0) {
        const CellRange ref = CellRange::fromString(m_editor->text().mid(m_pointInsertPosition, m_pointInsertLength));
        if (ref.isValid()) {
            QPen pen(palette().color(QPalette::Link), 2, Qt::DashLine);
            p.setPen(pen);
            p.drawRect(rangeRect(ref).adjusted(0, 0, -1, -1));
        }
    }
}

void SheetView::setCopyRange(const CellRange &range)
{
    m_copyRange = range;
    if (range.isValid()) {
        m_marqueeTimer.start();
    } else {
        m_marqueeTimer.stop();
    }
    viewport()->update();
}

QModelIndex SheetView::filterButtonAt(const QAbstractItemView *view, const QPoint &pos) const
{
    const Sheet *s = sheet();
    if (!s || !s->autoFilter().isValid()) {
        return {};
    }
    const QModelIndex index = view->indexAt(pos);
    const CellRange &range = s->autoFilter().range;
    if (!index.isValid() || index.row() != range.top || index.column() < range.left || index.column() > range.right) {
        return {};
    }
    return m_delegate->filterButtonRect(view->visualRect(index)).contains(pos) ? index : QModelIndex();
}

bool SheetView::filterButtonPress(QAbstractItemView *view, QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton || m_mode == Mode::Point) {
        return false;
    }
    const QModelIndex index = filterButtonAt(view, event->position().toPoint());
    if (!index.isValid()) {
        return false;
    }
    commitEditing();
    const QRect cell = view->visualRect(index);
    Q_EMIT filterMenuRequested(index.row(), index.column(), QRect(view->viewport()->mapToGlobal(cell.topLeft()), cell.size()));
    return true;
}

void SheetView::mousePressEvent(QMouseEvent *event)
{
    if (filterButtonPress(this, event)) {
        return;
    }
    const QModelIndex index = indexAt(event->position().toPoint());

    // Point mode: clicking a cell inserts its reference into the formula.
    if (m_editor && event->button() == Qt::LeftButton && index.isValid() && m_mode == Mode::Point) {
        const QString ref = CellPosition(index.row(), index.column()).toString();
        QString text = m_editor->text();
        int position = m_editor->cursorPosition();
        if (m_pointInsertPosition >= 0 && position == m_pointInsertPosition + m_pointInsertLength) {
            text.replace(m_pointInsertPosition, m_pointInsertLength, ref);
            position = m_pointInsertPosition;
        } else {
            text.insert(position, ref);
        }
        m_pointInsertPosition = position;
        m_pointInsertLength = int(ref.size());
        m_pointAnchor = CellPosition(index.row(), index.column());
        m_editor->setText(text);
        m_editor->setCursorPosition(position + int(ref.size()));
        m_editor->setFocus();
        viewport()->update();
        return;
    }
    if (m_editor && event->button() == Qt::LeftButton) {
        commitEditing();
    }

    if (event->button() == Qt::LeftButton && fillHandleRect().contains(event->position().toPoint())) {
        m_fillDragging = true;
        m_fillSource = activeRange();
        m_fillTarget = m_fillSource;
        return;
    }
    QTableView::mousePressEvent(event);
}

void SheetView::mouseMoveEvent(QMouseEvent *event)
{
    const QPoint pos = event->position().toPoint();
    if (m_editor && m_pointInsertPosition >= 0 && (event->buttons() & Qt::LeftButton)) {
        const QModelIndex index = indexAt(pos);
        if (index.isValid()) {
            const CellRange range(std::min(m_pointAnchor.row, index.row()),
                                  std::min(m_pointAnchor.column, index.column()),
                                  std::max(m_pointAnchor.row, index.row()),
                                  std::max(m_pointAnchor.column, index.column()));
            const QString ref = range.toString();
            QString text = m_editor->text();
            text.replace(m_pointInsertPosition, m_pointInsertLength, ref);
            m_pointInsertLength = int(ref.size());
            m_editor->setText(text);
            m_editor->setCursorPosition(m_pointInsertPosition + m_pointInsertLength);
            viewport()->update();
        }
        return;
    }
    if (m_fillDragging) {
        const QModelIndex index = indexAt(pos);
        if (index.isValid()) {
            CellRange target = m_fillSource;
            const int dRow =
                index.row() > m_fillSource.bottom ? index.row() - m_fillSource.bottom : (index.row() < m_fillSource.top ? index.row() - m_fillSource.top : 0);
            const int dColumn = index.column() > m_fillSource.right ? index.column() - m_fillSource.right
                                                                    : (index.column() < m_fillSource.left ? index.column() - m_fillSource.left : 0);
            if (std::abs(dRow) >= std::abs(dColumn)) {
                if (dRow > 0) {
                    target.bottom = index.row();
                } else if (dRow < 0) {
                    target.top = index.row();
                }
            } else {
                if (dColumn > 0) {
                    target.right = index.column();
                } else if (dColumn < 0) {
                    target.left = index.column();
                }
            }
            m_fillTarget = target;
            viewport()->update();
        }
        return;
    }
    if (!event->buttons()) {
        viewport()->setCursor(fillHandleRect().contains(pos) ? Qt::CrossCursor : Qt::ArrowCursor);
    }
    QTableView::mouseMoveEvent(event);
}

void SheetView::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_fillDragging) {
        m_fillDragging = false;
        if (m_fillTarget.isValid() && !(m_fillTarget == m_fillSource)) {
            Q_EMIT autoFillRequested(m_fillSource, m_fillTarget);
            selectRange(m_fillTarget);
        }
        viewport()->update();
        return;
    }
    if (m_editor && m_pointInsertPosition >= 0) {
        m_editor->setFocus();
        return;
    }
    QTableView::mouseReleaseEvent(event);
}

void SheetView::wheelEvent(QWheelEvent *event)
{
    if (event->modifiers() & Qt::ControlModifier) {
        const int steps = event->angleDelta().y() / 120;
        if (steps != 0) {
            setZoom(m_zoom + steps * 10);
        }
        event->accept();
        return;
    }
    // Wheeling on at the end of the scroll range scrolls further, as in Microsoft Excel.
    const bool horizontal = (event->modifiers() & Qt::ShiftModifier) || event->angleDelta().x() != 0;
    const int delta = horizontal && event->angleDelta().x() != 0 ? event->angleDelta().x() : event->angleDelta().y();
    if (delta < 0) {
        QScrollBar *bar = horizontal ? horizontalScrollBar() : verticalScrollBar();
        const QHeaderView *header = horizontal ? horizontalHeader() : verticalHeader();
        const int viewportSize = horizontal ? viewport()->width() : viewport()->height();
        const int distance = std::max(1, -delta / 120) * QApplication::wheelScrollLines() * bar->singleStep();
        if (bar->value() + distance > bar->maximum()) {
            bar->setMaximum(std::min(bar->value() + distance, std::max(0, header->length() - viewportSize)));
        }
    }
    QTableView::wheelEvent(event);
}

void SheetView::currentChanged(const QModelIndex &current, const QModelIndex &previous)
{
    QTableView::currentChanged(current, previous);
    if (current.isValid()) {
        if (sheet()) {
            sheet()->setActiveCell(CellPosition(current.row(), current.column()));
        }
        Q_EMIT currentCellChanged(CellPosition(current.row(), current.column()));
    }
    viewport()->update();
}

void SheetView::selectionChanged(const QItemSelection &selected, const QItemSelection &deselected)
{
    QTableView::selectionChanged(selected, deselected);
    viewport()->update();
    Q_EMIT selectionRangesChanged();
}

bool SheetView::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::MouseButtonRelease) {
        const double ppp = pixelsPerPoint();
        auto isHeaderViewport = [this, watched](Qt::Orientation o) {
            if (watched == (o == Qt::Horizontal ? horizontalHeader() : verticalHeader())->viewport()) {
                return true;
            }
            for (FrozenView *v : {m_frozenTop.data(), m_frozenLeft.data(), m_frozenCorner.data()}) {
                if (v && watched == (o == Qt::Horizontal ? v->horizontalHeader() : v->verticalHeader())->viewport()) {
                    return true;
                }
            }
            return false;
        };
        if (isHeaderViewport(Qt::Horizontal) && !m_pendingColumnResize.isEmpty()) {
            const int resized = *m_pendingColumnResize.cbegin();
            const double width = horizontalHeader()->sectionSize(resized) / ppp;
            QList<int> columns(m_pendingColumnResize.cbegin(), m_pendingColumnResize.cend());
            // Resizing one of several selected columns resizes all of them, as in Microsoft Excel.
            for (const CellRange &r : selectedRanges()) {
                if (r.rowCount() == SheetLimits::MaxRows && r.left <= resized && resized <= r.right && r.columnCount() < 1000) {
                    for (int c = r.left; c <= r.right; ++c) {
                        if (!columns.contains(c)) {
                            columns.append(c);
                        }
                    }
                }
            }
            m_pendingColumnResize.clear();
            Q_EMIT columnWidthsChanged(columns, width);
        } else if (isHeaderViewport(Qt::Vertical) && !m_pendingRowResize.isEmpty()) {
            const int resized = *m_pendingRowResize.cbegin();
            const double height = verticalHeader()->sectionSize(resized) / ppp;
            QList<int> rows(m_pendingRowResize.cbegin(), m_pendingRowResize.cend());
            for (const CellRange &r : selectedRanges()) {
                if (r.columnCount() == SheetLimits::MaxColumns && r.top <= resized && resized <= r.bottom && r.rowCount() < 10000) {
                    for (int row = r.top; row <= r.bottom; ++row) {
                        if (!rows.contains(row)) {
                            rows.append(row);
                        }
                    }
                }
            }
            m_pendingRowResize.clear();
            Q_EMIT rowHeightsChanged(rows, height);
        }
    }
    return QTableView::eventFilter(watched, event);
}

void SheetView::changeEvent(QEvent *event)
{
    QTableView::changeEvent(event);
    if (event->type() == QEvent::FontChange || event->type() == QEvent::ApplicationFontChange) {
        updateHeaderFonts();
    }
    // Colour scheme changed (System Settings or Settings ▸ Window Color Scheme). Qt sends
    // ApplicationPaletteChange to windows only; child widgets get PaletteChange.
    const bool paletteChanged = event->type() == QEvent::PaletteChange || event->type() == QEvent::ApplicationPaletteChange;
    if ((paletteChanged || event->type() == QEvent::StyleChange) && !m_updatingPalette) {
        updateSelectionPalette();
    }
}
