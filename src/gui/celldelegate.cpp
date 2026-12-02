/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "celldelegate.h"

#include "cellpainter.h"
#include "core/sheet.h"
#include "formulahint.h"
#include "sheetmodel.h"
#include "sheetview.h"

#include <QApplication>
#include <QIcon>
#include <QKeyEvent>
#include <QPainter>
#include <QStyle>
#include <QStyleOptionButton>

#include <cmath>

CellEditor::CellEditor(QWidget *parent)
    : QLineEdit(parent)
{
    setFrame(false);
    setAccessibleName(QStringLiteral("Cell editor"));
    connect(this, &QLineEdit::textEdited, this, [this] {
        FormulaHint::update(this);
    });
    connect(this, &QLineEdit::cursorPositionChanged, this, [this] {
        FormulaHint::update(this);
    });
}

bool CellEditor::event(QEvent *event)
{
    // Tab would otherwise be consumed by focus navigation before keyPressEvent().
    if (event->type() == QEvent::KeyPress) {
        auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Tab || key->key() == Qt::Key_Backtab) {
            keyPressEvent(key);
            return true;
        }
    }
    return QLineEdit::event(event);
}

void CellEditor::keyPressEvent(QKeyEvent *event)
{
    const bool shift = event->modifiers() & Qt::ShiftModifier;
    switch (event->key()) {
    case Qt::Key_Return:
    case Qt::Key_Enter:
        if (event->modifiers() & Qt::ControlModifier) {
            Q_EMIT commitRequested(Move::FillSelection);
        } else {
            Q_EMIT commitRequested(shift ? Move::Up : Move::Down);
        }
        return;
    case Qt::Key_Tab:
        Q_EMIT commitRequested(Move::Right);
        return;
    case Qt::Key_Backtab:
        Q_EMIT commitRequested(Move::Left);
        return;
    case Qt::Key_Escape:
        Q_EMIT cancelRequested();
        return;
    case Qt::Key_F2:
        m_enterMode = !m_enterMode;
        return;
    case Qt::Key_Up:
    case Qt::Key_Down:
    case Qt::Key_Left:
    case Qt::Key_Right:
        if (m_enterMode && !(event->modifiers() & (Qt::ControlModifier | Qt::AltModifier))) {
            static const QHash<int, Move> moves = {{Qt::Key_Up, Move::Up},
                                                   {Qt::Key_Down, Move::Down},
                                                   {Qt::Key_Left, Move::Left},
                                                   {Qt::Key_Right, Move::Right}};
            Q_EMIT commitRequested(moves.value(event->key()));
            return;
        }
        break;
    default:
        break;
    }
    QLineEdit::keyPressEvent(event);
}

namespace
{
double luminance(const QColor &c)
{
    auto channel = [](double v) {
        v /= 255.0;
        return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * channel(c.red()) + 0.7152 * channel(c.green()) + 0.0722 * channel(c.blue());
}

double contrastRatio(const QColor &a, const QColor &b)
{
    const double la = luminance(a);
    const double lb = luminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}
}

CellDelegate::CellDelegate(SheetView *view)
    : QStyledItemDelegate(view)
    , m_view(view)
{
}

QRect CellDelegate::filterButtonRect(const QRect &cell) const
{
    // A square at the cell's bottom right, as in Microsoft Excel; it scales with the zoom.
    const int side = std::min({qRound(18 * m_view->zoom() / 100.0), cell.height() - 2, cell.width() - 2});
    return side < 6 ? QRect() : QRect(cell.right() - side, cell.bottom() - side, side, side);
}

void CellDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    paintCell(painter, option, index);

    const auto *model = static_cast<const SheetModel *>(index.model());
    const Sheet *sheet = model->sheet();
    if (!sheet || !sheet->autoFilter().isValid()) {
        return;
    }
    const AutoFilter &filter = sheet->autoFilter();
    if (index.row() != filter.range.top || index.column() < filter.range.left || index.column() > filter.range.right) {
        return;
    }
    const QRect rect = filterButtonRect(option.rect);
    if (rect.isEmpty()) {
        return;
    }
    // A button in the desktop's style and colours: an arrow, or a funnel while the column is filtered.
    const QWidget *widget = option.widget;
    QStyle *style = widget ? widget->style() : QApplication::style();
    QStyleOptionButton button;
    button.initFrom(widget ? widget : m_view);
    button.rect = rect;
    button.state = QStyle::State_Enabled | QStyle::State_Raised | QStyle::State_Active;
    painter->save();
    painter->setClipRect(option.rect);
    style->drawControl(QStyle::CE_PushButtonBevel, &button, painter, widget);
    const int margin = std::max(2, rect.width() / 5);
    const QRect inner = rect.adjusted(margin, margin, -margin, -margin);
    if (filter.columnFilter(index.column())) {
        QIcon::fromTheme(QStringLiteral("view-filter")).paint(painter, inner);
    } else {
        QStyleOption arrow;
        arrow.initFrom(widget ? widget : m_view);
        arrow.rect = inner;
        arrow.state = QStyle::State_Enabled | QStyle::State_Active;
        style->drawPrimitive(QStyle::PE_IndicatorArrowDown, &arrow, painter, widget);
    }
    painter->restore();
}

void CellDelegate::paintCell(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    const auto *model = static_cast<const SheetModel *>(index.model());
    CellPainter::Options o;
    o.text = index.data(Qt::DisplayRole).toString();
    o.format = reinterpret_cast<const CellFormat *>(index.data(SheetModel::CellFormatRole).value<quintptr>());
    o.valueType = Value::Type(index.data(SheetModel::ValueTypeRole).toInt());
    o.scale = m_view->pixelsPerPoint();
    QFont font = model->cellFont(index.row(), index.column());
    font.setPointSizeF(font.pointSizeF() * m_view->zoom() / 100.0);
    o.font = font;
    const QVariant foreground = index.data(Qt::ForegroundRole);
    if (foreground.isValid()) {
        o.textColor = foreground.value<QColor>();
        // Microsoft Excel draws cells on white. On a dark colour scheme, explicit text colours
        // chosen for white paper (navy, black) are flipped in lightness when they
        // would be unreadable, like Office's dark mode does.
        const QColor base = option.palette.color(QPalette::Base);
        if (!(o.format && o.format->fillColor.isValid()) && qGray(base.rgb()) < 128 && contrastRatio(o.textColor, base) < 3.0) {
            float h, s, l, a;
            o.textColor.getHslF(&h, &s, &l, &a);
            o.textColor = QColor::fromHslF(h, s, 1.0f - l * 0.85f, a);
        }
    } else if (o.format && o.format->fillColor.isValid()) {
        // "Automatic" text on a filled cell: choose black or white for contrast, as on paper.
        o.textColor = qGray(o.format->fillColor.rgb()) > 140 ? QColor(Qt::black) : QColor(Qt::white);
    } else {
        o.textColor = option.palette.color(QPalette::Text);
    }
    o.drawGridlines = model->sheet() && model->sheet()->showGridlines();
    o.gridColor = CellPainter::gridColor(option.palette);
    o.automaticColor = option.palette.color(QPalette::Text);

    // Text overflow into empty neighbours: every cell of the spill draws the
    // origin's text clipped to itself, so painting order doesn't matter.
    const QPair<int, int> spill = m_view->spillAt(index.row(), index.column());
    if (spill.first >= 0) {
        o.drawRightGridline = index.column() == spill.second;
        // Offsets relative to this cell, so it works in frozen overlays too.
        const int here = m_view->columnViewportPosition(index.column());
        const int left = option.rect.left() - (here - m_view->columnViewportPosition(spill.first));
        const int right = option.rect.left() + (m_view->columnViewportPosition(spill.second) + m_view->columnWidth(spill.second) - here);
        const QRectF spillRect(left, option.rect.top(), right - left, option.rect.height());
        if (spill.first == index.column()) {
            o.textRect = spillRect;
            CellPainter::paint(painter, option.rect, o);
        } else {
            CellPainter::paint(painter, option.rect, o); // own fill, gridlines and borders
            const QModelIndex origin = index.model()->index(index.row(), spill.first);
            CellPainter::Options t = o;
            t.text = origin.data(Qt::DisplayRole).toString();
            t.format = reinterpret_cast<const CellFormat *>(origin.data(SheetModel::CellFormatRole).value<quintptr>());
            t.valueType = Value::Type(origin.data(SheetModel::ValueTypeRole).toInt());
            QFont originFont = model->cellFont(origin.row(), origin.column());
            originFont.setPointSizeF(originFont.pointSizeF() * m_view->zoom() / 100.0);
            t.font = originFont;
            const QVariant fg = origin.data(Qt::ForegroundRole);
            t.textColor = fg.isValid() ? fg.value<QColor>() : option.palette.color(QPalette::Text);
            t.textRect = spillRect;
            t.decorations = false;
            CellPainter::paint(painter, option.rect, t);
        }
    } else {
        CellPainter::paint(painter, option.rect, o);
    }

    // Selection: a translucent wash, except for the active cell (as in Microsoft Excel).
    if ((option.state & QStyle::State_Selected) && index != m_view->currentIndex()) {
        QColor wash = m_view->selectionColor();
        wash.setAlphaF(0.22f);
        painter->fillRect(option.rect, wash);
    }
}

QSize CellDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    Q_UNUSED(option)
    const auto *model = static_cast<const SheetModel *>(index.model());
    CellPainter::Options o;
    o.text = index.data(Qt::DisplayRole).toString();
    o.format = reinterpret_cast<const CellFormat *>(index.data(SheetModel::CellFormatRole).value<quintptr>());
    o.scale = m_view->pixelsPerPoint();
    QFont font = model->cellFont(index.row(), index.column());
    font.setPointSizeF(font.pointSizeF() * m_view->zoom() / 100.0);
    o.font = font;
    const QFontMetricsF fm(font);
    return QSize(int(std::ceil(CellPainter::preferredWidth(o))), int(std::ceil(fm.height() + 4)));
}

QWidget *CellDelegate::createEditor(QWidget *parent, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    Q_UNUSED(option)
    auto *editor = new CellEditor(parent);
    const auto *model = static_cast<const SheetModel *>(index.model());
    QFont font = model->cellFont(index.row(), index.column());
    font.setPointSizeF(font.pointSizeF() * m_view->zoom() / 100.0);
    editor->setFont(font);
    editor->setEnterMode(m_replace);
    m_view->registerEditor(editor);
    // The editor grows to the right as the text gets longer, like Microsoft Excel's.
    connect(editor, &QLineEdit::textChanged, editor, [editor, this](const QString &text) {
        const int needed = editor->fontMetrics().horizontalAdvance(text) + 12;
        const int maxWidth = m_view->viewport()->width() - editor->x();
        if (needed > editor->width()) {
            editor->resize(std::min(needed, std::max(maxWidth, editor->width())), editor->height());
        }
    });
    return editor;
}

void CellDelegate::setEditorData(QWidget *editor, const QModelIndex &index) const
{
    auto *line = static_cast<QLineEdit *>(editor);
    if (m_replace) {
        line->clear();
    } else {
        line->setText(index.data(Qt::EditRole).toString());
    }
}

void CellDelegate::setModelData(QWidget *editor, QAbstractItemModel *model, const QModelIndex &index) const
{
    auto *line = static_cast<QLineEdit *>(editor);
    model->setData(index, line->text(), Qt::EditRole);
}

void CellDelegate::updateEditorGeometry(QWidget *editor, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    Q_UNUSED(index)
    QRect r = option.rect.adjusted(1, 1, -1, -1);
    editor->setGeometry(r);
}

bool CellDelegate::eventFilter(QObject *object, QEvent *event)
{
    // Key handling is done by CellEditor itself; keep QStyledItemDelegate's
    // default filter from committing on Tab/Return behind our back.
    if (event->type() == QEvent::KeyPress) {
        return false;
    }
    if (event->type() == QEvent::FocusOut) {
        // Clicking cells in point mode must not close the editor.
        if (m_view->isPointing()) {
            return false;
        }
    }
    return QStyledItemDelegate::eventFilter(object, event);
}
