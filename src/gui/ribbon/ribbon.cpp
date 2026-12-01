/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "ribbon.h"

#include "gui/branding.h"
#include "ribbongroup.h"

#include <KLocalizedString>

#include <QApplication>
#include <QEvent>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QScrollArea>
#include <QStackedWidget>
#include <QStyle>
#include <QTabBar>
#include <QToolButton>
#include <QVBoxLayout>

RibbonPage::RibbonPage(QWidget *parent)
    : QWidget(parent)
{
    m_layout = new QHBoxLayout(this);
    m_layout->setContentsMargins(4, 2, 4, 2);
    m_layout->setSpacing(0);
    m_layout->addStretch(1);
}

RibbonGroup *RibbonPage::addGroup(const QString &title)
{
    auto *group = new RibbonGroup(title, this);
    m_layout->insertWidget(m_layout->count() - 1, group);
    m_groups.append(group);
    return group;
}

Ribbon::Ribbon(QWidget *parent)
    : QFrame(parent)
{
    setFrameShape(QFrame::NoFrame);
    setAutoFillBackground(true);
    setAccessibleName(i18nc("@info:whatsthis accessible name", "Ribbon"));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    m_tabRow = new QHBoxLayout;
    m_tabRow->setContentsMargins(4, 0, 4, 0);
    m_tabRow->setSpacing(2);

    // The File tab is a button in the accent colour, where Excel has its green File tab.
    m_fileButton = new QToolButton(this);
    m_fileButton->setText(i18nc("@action:button ribbon file tab", "&File"));
    m_fileButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
    m_fileButton->setAutoRaise(true);
    m_fileButton->setAutoFillBackground(true);
    m_fileButton->setToolTip(i18nc("@info:tooltip", "Open, save, print and share your workbook"));
    m_fileButton->setBackgroundRole(QPalette::Button);
    m_fileButton->setForegroundRole(QPalette::ButtonText);
    m_fileButton->setMinimumWidth(56);
    updateFileButtonPalette();
    connect(m_fileButton, &QToolButton::clicked, this, &Ribbon::fileButtonClicked);
    m_tabRow->addWidget(m_fileButton);

    m_tabs = new QTabBar(this);
    m_tabs->setDrawBase(false);
    m_tabs->setExpanding(false);
    m_tabs->setDocumentMode(true);
    m_tabs->setUsesScrollButtons(true);
    m_tabs->installEventFilter(this);
    m_tabRow->addWidget(m_tabs);
    m_tabRow->addStretch(1);

    layout->addLayout(m_tabRow);

    m_pages = new QStackedWidget(this);
    // Three rows of small buttons plus the group title, like Office's ribbon.
    const int rowHeight = std::max(style()->pixelMetric(QStyle::PM_SmallIconSize), fontMetrics().height()) + 12;
    m_pages->setFixedHeight(rowHeight * 3 + fontMetrics().height() + 10);
    layout->addWidget(m_pages);

    // Collapse button in the lower-right corner of the ribbon ("Collapse the Ribbon").
    m_collapseButton = new QToolButton(m_pages);
    m_collapseButton->setAutoRaise(true);
    m_collapseButton->setIcon(QIcon::fromTheme(QStringLiteral("go-up")));
    m_collapseButton->setToolTip(i18nc("@info:tooltip", "Collapse the Ribbon (Ctrl+F1)"));
    m_collapseButton->setAccessibleName(i18nc("@action:button", "Collapse the Ribbon"));
    m_collapseButton->setFixedSize(20, 20);
    connect(m_collapseButton, &QToolButton::clicked, this, [this] {
        // While a collapsed ribbon is shown temporarily, the button pins it.
        setCollapsed(!m_collapsed);
    });
    m_pages->installEventFilter(this);

    connect(m_tabs, &QTabBar::currentChanged, m_pages, &QStackedWidget::setCurrentIndex);
    connect(m_tabs, &QTabBar::currentChanged, this, &Ribbon::adaptToWidth);
    connect(m_tabs, &QTabBar::tabBarClicked, this, [this](int index) {
        if (m_collapsed && index >= 0) {
            m_tabs->setCurrentIndex(index);
            showTemporarily();
        }
    });
    connect(m_tabs, &QTabBar::tabBarDoubleClicked, this, [this] {
        setCollapsed(!m_collapsed);
    });
}

RibbonPage *Ribbon::addPage(const QString &title)
{
    auto *page = new RibbonPage;
    // Pages scroll horizontally when the window is narrow rather than clipping groups.
    auto *scroll = new QScrollArea;
    scroll->setWidget(page);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->viewport()->setAutoFillBackground(false);
    page->setAutoFillBackground(false);
    m_pages->addWidget(scroll);
    m_tabs->addTab(title);
    m_pageList.append(page);
    return page;
}

void Ribbon::updateHeight()
{
    int height = 0;
    for (int i = 0; i < m_pages->count(); ++i) {
        auto *scroll = qobject_cast<QScrollArea *>(m_pages->widget(i));
        if (scroll && scroll->widget()) {
            height = std::max(height, scroll->widget()->sizeHint().height());
        }
    }
    // Leave room for a horizontal scroll bar when the window is too narrow.
    m_pages->setFixedHeight(height + style()->pixelMetric(QStyle::PM_ScrollBarExtent));
}

void Ribbon::adaptToWidth()
{
    RibbonPage *page = m_pageList.value(m_tabs->currentIndex());
    if (!page) {
        return;
    }
    const int available = m_pages->width() - 4;
    const QList<RibbonGroup *> groups = page->groups();
    for (RibbonGroup *g : groups) {
        g->setCollapsed(false);
    }
    page->layout()->invalidate();
    for (auto it = groups.crbegin(); it != groups.crend(); ++it) {
        if (page->layout()->sizeHint().width() <= available) {
            break;
        }
        (*it)->setCollapsed(true);
        page->layout()->invalidate();
    }
}

void Ribbon::setCurrentPage(int index)
{
    m_tabs->setCurrentIndex(index);
}

int Ribbon::currentPage() const
{
    return m_tabs->currentIndex();
}

void Ribbon::setCornerWidget(QWidget *widget)
{
    m_tabRow->addWidget(widget);
}

void Ribbon::setCollapsed(bool collapsed)
{
    if (m_temporarilyShown) {
        dismissTemporaryPage();
    }
    if (m_collapsed == collapsed) {
        return;
    }
    m_collapsed = collapsed;
    m_pages->setVisible(!collapsed);
    Q_EMIT collapsedChanged(collapsed);
}

void Ribbon::showTemporarily()
{
    if (m_temporarilyShown) {
        return;
    }
    // Show the page as a popup overlapping the document, like Office does.
    m_temporarilyShown = true;
    m_pages->setParent(window(), Qt::Popup | Qt::FramelessWindowHint);
    m_pages->setFixedWidth(width());
    m_pages->move(mapToGlobal(QPoint(0, height())));
    m_pages->show();
    m_collapseButton->setIcon(QIcon::fromTheme(QStringLiteral("window-pin"), QIcon::fromTheme(QStringLiteral("go-down"))));
    m_collapseButton->setToolTip(i18nc("@info:tooltip", "Pin the Ribbon (Ctrl+F1)"));
}

void Ribbon::dismissTemporaryPage()
{
    // Also close any collapsed group's popup.
    for (RibbonPage *page : std::as_const(m_pageList)) {
        for (RibbonGroup *g : page->groups()) {
            g->closePopup();
        }
    }
    if (!m_temporarilyShown) {
        return;
    }
    m_temporarilyShown = false;
    m_pages->hide();
    m_pages->setParent(this, Qt::Widget);
    m_pages->setMinimumWidth(0);
    m_pages->setMaximumWidth(QWIDGETSIZE_MAX);
    static_cast<QVBoxLayout *>(layout())->addWidget(m_pages);
    m_pages->setVisible(!m_collapsed);
    m_collapseButton->setIcon(QIcon::fromTheme(QStringLiteral("go-up")));
    m_collapseButton->setToolTip(i18nc("@info:tooltip", "Collapse the Ribbon (Ctrl+F1)"));
}

bool Ribbon::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_pages) {
        if (event->type() == QEvent::Resize) {
            QMetaObject::invokeMethod(this, &Ribbon::adaptToWidth, Qt::QueuedConnection);
        }
        if (event->type() == QEvent::Resize || event->type() == QEvent::Show) {
            m_collapseButton->move(m_pages->width() - m_collapseButton->width() - 2, m_pages->height() - m_collapseButton->height() - 2);
            m_collapseButton->raise();
        } else if (event->type() == QEvent::Hide && m_temporarilyShown) {
            // Popup closed by clicking elsewhere.
            QMetaObject::invokeMethod(this, &Ribbon::dismissTemporaryPage, Qt::QueuedConnection);
        }
    }
    return QFrame::eventFilter(watched, event);
}

void Ribbon::changeEvent(QEvent *event)
{
    QFrame::changeEvent(event);
    // Windows get ApplicationPaletteChange, child widgets PaletteChange.
    if (event->type() == QEvent::PaletteChange || event->type() == QEvent::ApplicationPaletteChange) {
        updateFileButtonPalette();
    }
}

void Ribbon::updateFileButtonPalette()
{
    m_fileButton->setPalette(Branding::accentPalette(QApplication::palette()));
}
