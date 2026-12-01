/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "ribbongroup.h"

#include <KLocalizedString>

#include <QAction>
#include <QEvent>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QSpacerItem>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>

namespace
{
constexpr int Rows = 3;
}

RibbonGroup::RibbonGroup(const QString &title, QWidget *parent)
    : QWidget(parent)
    , m_title(title)
{
    setAccessibleName(title);

    auto *outer = new QHBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    // All controls live in m_content so a collapsed group can show them in a popup.
    m_content = new QWidget(this);
    // Fill the page height so every group's title sits on the same baseline.
    m_content->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    auto *contentLayout = new QVBoxLayout(m_content);
    contentLayout->setContentsMargins(3, 2, 4, 0);
    contentLayout->setSpacing(0);

    m_grid = new QGridLayout;
    m_grid->setContentsMargins(0, 0, 0, 0);
    m_grid->setHorizontalSpacing(2);
    m_grid->setVerticalSpacing(1);
    contentLayout->addLayout(m_grid, 1);
    // Always three rows tall, so titles line up across groups.
    const int rowHeight = std::max(style()->pixelMetric(QStyle::PM_SmallIconSize), fontMetrics().height()) + 10;
    for (int r = 0; r < Rows; ++r) {
        m_grid->setRowMinimumHeight(r, rowHeight);
    }
    // Rows made of fixed-height buttons would cap the group's height and get it
    // vertically centred on the page; this spacer row lets every group fill it.
    m_grid->addItem(new QSpacerItem(0, 0, QSizePolicy::Minimum, QSizePolicy::Expanding), Rows, 0);

    // Fixed-height title strip: extra height always goes to the grid above it.
    auto *titleStrip = new QWidget(m_content);
    auto *bottom = new QHBoxLayout(titleStrip);
    bottom->setContentsMargins(0, 0, 0, 0);
    bottom->setSpacing(0);
    m_titleLabel = new QLabel(title, titleStrip);
    m_titleLabel->setAlignment(Qt::AlignCenter);
    QFont small = m_titleLabel->font();
    small.setPointSizeF(small.pointSizeF() * 0.9);
    m_titleLabel->setFont(small);
    m_titleLabel->setForegroundRole(QPalette::PlaceholderText);
    bottom->addWidget(m_titleLabel, 1);
    titleStrip->setFixedHeight(std::max(QFontMetrics(small).height(), 16) + 2);
    contentLayout->addWidget(titleStrip);
    m_titleStrip = titleStrip;
    outer->addWidget(m_content);

    m_collapsedButton = new QToolButton(this);
    m_collapsedButton->setText(title + QStringLiteral(" ▾"));
    m_collapsedButton->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    m_collapsedButton->setAutoRaise(true);
    m_collapsedButton->setPopupMode(QToolButton::InstantPopup);
    m_collapsedButton->setArrowType(Qt::NoArrow);
    const int iconSize = style()->pixelMetric(QStyle::PM_LargeIconSize);
    m_collapsedButton->setIconSize(QSize(iconSize, iconSize));
    m_collapsedButton->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Expanding);
    m_collapsedButton->setAccessibleName(title);
    m_collapsedButton->setToolTip(title);
    m_collapsedButton->hide();
    connect(m_collapsedButton, &QToolButton::clicked, this, &RibbonGroup::showPopup);
    outer->addWidget(m_collapsedButton);
}

QToolButton *RibbonGroup::smallButton(QAction *action, bool showText, QMenu *menu, bool splitButton)
{
    auto *button = new QToolButton;
    button->setDefaultAction(action);
    button->setAutoRaise(true);
    button->setFocusPolicy(Qt::TabFocus);
    const int iconSize = button->style()->pixelMetric(QStyle::PM_SmallIconSize);
    button->setIconSize(QSize(iconSize, iconSize));
    button->setToolButtonStyle(showText ? Qt::ToolButtonTextBesideIcon : Qt::ToolButtonIconOnly);
    if (menu) {
        button->setMenu(menu);
        button->setPopupMode(splitButton ? QToolButton::MenuButtonPopup : QToolButton::InstantPopup);
    }
    // Icon-only buttons need an accessible name (HIG: Text and Labels).
    button->setAccessibleName(action->iconText());
    return button;
}

QToolButton *RibbonGroup::addLargeButton(QAction *action, QMenu *menu, bool splitButton)
{
    auto *button = new QToolButton(m_content);
    button->setDefaultAction(action);
    button->setAutoRaise(true);
    button->setFocusPolicy(Qt::TabFocus);
    const int iconSize = style()->pixelMetric(QStyle::PM_LargeIconSize);
    button->setIconSize(QSize(iconSize, iconSize));
    button->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    // Never narrower than the label (an explicit minimum width would override that).
    button->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Expanding);
    button->setAccessibleName(action->iconText());
    if (menu) {
        button->setMenu(menu);
        button->setPopupMode(splitButton ? QToolButton::MenuButtonPopup : QToolButton::InstantPopup);
    }
    m_grid->addWidget(button, 0, nextColumn(), Rows, 1);
    return button;
}

QList<QToolButton *> RibbonGroup::addSmallColumn(const QList<QAction *> &actions)
{
    QList<QToolButton *> buttons;
    const int column = nextColumn();
    int row = 0;
    for (QAction *action : actions) {
        if (!action) {
            continue;
        }
        QToolButton *button = smallButton(action, true);
        button->setParent(m_content);
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        m_grid->addWidget(button, row++, column, Qt::AlignLeft);
        buttons.append(button);
        if (row >= Rows) {
            break;
        }
    }
    return buttons;
}

void RibbonGroup::addRow(int row, int column, const QList<QWidget *> &widgets, int columnSpan)
{
    auto *container = new QWidget(m_content);
    auto *layout = new QHBoxLayout(container);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(1);
    for (QWidget *w : widgets) {
        if (!w) {
            // nullptr = visual separator
            auto *line = new QFrame(container);
            line->setFrameShape(QFrame::VLine);
            line->setFrameShadow(QFrame::Sunken);
            line->setFixedWidth(6);
            layout->addWidget(line);
            continue;
        }
        layout->addWidget(w);
    }
    layout->addStretch(1);
    m_grid->addWidget(container, row, column, 1, columnSpan);
}

void RibbonGroup::addWidget(QWidget *widget, int row, int column, int rowSpan, int columnSpan)
{
    widget->setParent(m_content);
    m_grid->addWidget(widget, row, column, rowSpan, columnSpan);
}

int RibbonGroup::nextColumn() const
{
    return m_grid->columnCount() == 1 && m_grid->count() == 0 ? 0 : m_grid->columnCount();
}

void RibbonGroup::setDialogLauncher(QAction *action)
{
    if (!m_launcher) {
        m_launcher = new QToolButton(m_titleStrip);
        m_launcher->setAutoRaise(true);
        m_launcher->setIconSize(QSize(10, 10));
        m_launcher->setFixedSize(16, 16);
        m_launcher->setToolButtonStyle(Qt::ToolButtonIconOnly);
        static_cast<QHBoxLayout *>(m_titleStrip->layout())->addWidget(m_launcher, 0, Qt::AlignRight | Qt::AlignVCenter);
    }
    // The launcher shows a fixed glyph; the action keeps its own icon for menus and search.
    auto *proxy = new QAction(QIcon::fromTheme(QStringLiteral("arrow-down-double"), QIcon::fromTheme(QStringLiteral("go-bottom"))), action->text(), m_launcher);
    proxy->setToolTip(action->toolTip().isEmpty() ? action->text() : action->toolTip());
    connect(proxy, &QAction::triggered, action, &QAction::trigger);
    m_launcher->setDefaultAction(proxy);
    m_launcher->setAccessibleName(i18nc("@info:whatsthis accessible name", "%1 dialog", m_title));
}

QIcon RibbonGroup::representativeIcon() const
{
    // The first button with an icon stands for the whole group.
    for (QToolButton *button : m_content->findChildren<QToolButton *>()) {
        if (button != m_launcher && !button->icon().isNull()) {
            return button->icon();
        }
    }
    return QIcon::fromTheme(QStringLiteral("application-menu"));
}

void RibbonGroup::setCollapsed(bool collapsed)
{
    if (collapsed == m_collapsed) {
        return;
    }
    closePopup();
    m_collapsed = collapsed;
    if (collapsed) {
        m_collapsedButton->setIcon(representativeIcon());
    }
    m_content->setVisible(!collapsed);
    m_collapsedButton->setVisible(collapsed);
    updateGeometry();
}

void RibbonGroup::showPopup()
{
    if (m_popup) {
        return;
    }
    m_popup = new QFrame(this, Qt::Popup);
    m_popup->setFrameShape(QFrame::StyledPanel);
    m_popup->setAttribute(Qt::WA_DeleteOnClose);
    m_popup->setAccessibleName(m_title);
    auto *layout = new QVBoxLayout(m_popup);
    layout->setContentsMargins(2, 2, 2, 2);
    layout->addWidget(m_content);
    m_content->show();
    m_popup->installEventFilter(this);
    m_popup->adjustSize();
    m_popup->move(m_collapsedButton->mapToGlobal(QPoint(0, m_collapsedButton->height())));
    m_popup->show();
}

void RibbonGroup::closePopup()
{
    if (m_popup) {
        m_popup->close();
    }
}

bool RibbonGroup::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_popup && event->type() == QEvent::Hide) {
        // Put the controls back into the (collapsed) group.
        m_content->hide();
        m_content->setParent(this);
        static_cast<QHBoxLayout *>(layout())->insertWidget(0, m_content);
        m_content->setVisible(!m_collapsed);
    }
    return QWidget::eventFilter(watched, event);
}

void RibbonGroup::paintEvent(QPaintEvent *event)
{
    QWidget::paintEvent(event);
    // Vertical separator on the right edge, as in Office.
    QPainter p(this);
    QColor line = palette().color(QPalette::WindowText);
    line.setAlphaF(0.18f);
    p.setPen(line);
    p.drawLine(width() - 1, 6, width() - 1, height() - 6);
}
