/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "ribbon.h"

#include "ribbongroup.h"

#include <KLocalizedString>

#include <QEvent>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QScrollArea>
#include <QStackedWidget>
#include <QStyle>
#include <QStyleOptionTab>
#include <QStylePainter>
#include <QTabBar>
#include <QToolButton>
#include <QVBoxLayout>

namespace
{
/**
 * The ribbon's tab bar, with a gap after the File tab holding a separator, so
 * File is set apart from Home without the separator being part of File.
 */
class RibbonTabBar : public QTabBar
{
public:
    using QTabBar::QTabBar;

    /// The space after tab @p index that isn't part of the tab (only after File).
    QRect gapRect(int index) const
    {
        if (index != Ribbon::FileTab || count() <= 1) {
            return {};
        }
        const QRect tab = tabRect(index);
        return QRect(tab.right() - gapWidth() + 1, tab.top(), gapWidth(), tab.height());
    }

protected:
    QSize tabSizeHint(int index) const override
    {
        QSize size = QTabBar::tabSizeHint(index);
        if (index == Ribbon::FileTab) {
            size.rwidth() += gapWidth();
        }
        return size;
    }

    bool event(QEvent *event) override
    {
        // Hovering moves between File and the gap without changing the hovered tab,
        // so QTabBar wouldn't repaint File's highlight on its own.
        if (event->type() == QEvent::HoverMove || event->type() == QEvent::HoverLeave) {
            const bool inGap = event->type() == QEvent::HoverMove && gapRect(Ribbon::FileTab).contains(static_cast<QHoverEvent *>(event)->position().toPoint());
            if (inGap != m_hoveringGap) {
                m_hoveringGap = inGap;
                update(tabRect(Ribbon::FileTab));
            }
        }
        return QTabBar::event(event);
    }

    void paintEvent(QPaintEvent *event) override
    {
        // As QTabBar paints its tabs (selected one last), except that File leaves out the gap.
        QStylePainter painter(this);
        const auto paintTab = [&](int index) {
            QStyleOptionTab opt;
            initStyleOption(&opt, index);
            if (index == Ribbon::FileTab) {
                // Styles paint each tab into the next by the overlap; the gap is no next tab.
                opt.rect.setRight(gapRect(index).left() - 1 - style()->pixelMetric(QStyle::PM_TabBarTabOverlap, nullptr, this));
                // The gap keeps File from touching Home: otherwise a style may stretch File under
                // a selected Home (Breeze does, for its rounded corner), off-centring the separator.
                opt.selectedPosition = QStyleOptionTab::NotAdjacent;
                if (m_hoveringGap) {
                    opt.state &= ~QStyle::State_MouseOver;
                }
            }
            if (opt.rect.intersects(event->rect())) {
                painter.drawControl(QStyle::CE_TabBarTab, opt);
            }
        };
        for (int index = 0; index < count(); ++index) {
            if (index != currentIndex()) {
                paintTab(index);
            }
        }
        if (currentIndex() >= 0) {
            paintTab(currentIndex());
        }

        const QRect gap = gapRect(Ribbon::FileTab);
        if (gap.isValid()) {
            // A toolbar separator, text-high and centred.
            QStyleOption opt;
            opt.initFrom(this);
            opt.state |= QStyle::State_Horizontal;
            const int height = fontMetrics().height();
            opt.rect = QRect(gap.left(), gap.center().y() - height / 2, gap.width(), height);
            painter.drawPrimitive(QStyle::PE_IndicatorToolBarSeparator, opt);
        }
    }

private:
    int gapWidth() const
    {
        return style()->pixelMetric(QStyle::PM_ToolBarSeparatorExtent, nullptr, this)
            + 2 * style()->pixelMetric(QStyle::PM_LayoutHorizontalSpacing, nullptr, this);
    }

    bool m_hoveringGap = false;
};
}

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

    auto *tabs = new RibbonTabBar(this);
    m_tabs = tabs;
    m_tabs->setDrawBase(false);
    m_tabs->setExpanding(false);
    m_tabs->setDocumentMode(true);
    m_tabs->setUsesScrollButtons(true);
    m_tabs->installEventFilter(this);

    // File is a real tab, so it looks exactly like the others (as in Microsoft Excel), set apart
    // from Home by a separator in a gap after it (see RibbonTabBar). It opens the File
    // view and never becomes the current tab.
    m_tabs->addTab(i18nc("@action:button ribbon file tab", "&File"));
    m_tabs->setTabToolTip(FileTab, i18nc("@info:tooltip", "Open, save, print and share your workbook"));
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

    connect(m_tabs, &QTabBar::currentChanged, this, [this](int index) {
        if (index == FileTab) {
            // Reached by arrow keys or the mouse wheel: stay on the page (clicks and Alt+F
            // are handled in eventFilter()).
            if (m_tabs->count() > 1) {
                m_tabs->setCurrentIndex(m_lastPageTab);
            }
            return;
        }
        m_lastPageTab = index;
        m_pages->setCurrentIndex(index - 1);
        adaptToWidth();
    });
    connect(m_tabs, &QTabBar::tabBarClicked, this, [this](int index) {
        if (m_collapsed && index > FileTab) {
            m_tabs->setCurrentIndex(index);
            showTemporarily();
        }
    });
    connect(m_tabs, &QTabBar::tabBarDoubleClicked, this, [this](int index) {
        if (index > FileTab) {
            setCollapsed(!m_collapsed);
        }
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
    if (m_tabs->currentIndex() == FileTab) {
        m_tabs->setCurrentIndex(m_pageList.size()); // the first page
    }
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
    RibbonPage *page = m_pageList.value(currentPage());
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
    m_tabs->setCurrentIndex(index + 1); // tab 0 is File
}

int Ribbon::currentPage() const
{
    return m_tabs->currentIndex() - 1;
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
    if (watched == m_tabs) {
        // File opens the File view instead of being selected.
        switch (event->type()) {
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonDblClick: {
            auto *mouse = static_cast<QMouseEvent *>(event);
            const QPoint pos = mouse->position().toPoint();
            if (static_cast<RibbonTabBar *>(m_tabs)->gapRect(FileTab).contains(pos)) {
                return true; // the separator's gap is not part of any tab
            }
            if (mouse->button() == Qt::LeftButton && m_tabs->tabAt(pos) == FileTab) {
                if (event->type() == QEvent::MouseButtonPress) {
                    Q_EMIT fileButtonClicked();
                }
                return true;
            }
            break;
        }
        case QEvent::Shortcut:
            if (static_cast<QShortcutEvent *>(event)->key() == QKeySequence::mnemonic(m_tabs->tabText(FileTab))) {
                Q_EMIT fileButtonClicked(); // Alt+F
                return true;
            }
            break;
        default:
            break;
        }
    }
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
