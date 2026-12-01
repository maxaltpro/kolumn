/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "sheettabbar.h"

#include "core/workbook.h"

#include <KLocalizedString>

#include <QHBoxLayout>
#include <QPainter>
#include <QToolButton>

#include <algorithm>

void SheetTabs::paintEvent(QPaintEvent *event)
{
    QTabBar::paintEvent(event);
    QPainter p(this);
    for (int i = 0; i < count(); ++i) {
        const QColor color = tabData(i).value<QColor>();
        if (color.isValid()) {
            const QRect r = tabRect(i);
            p.fillRect(QRect(r.left() + 4, r.bottom() - 3, r.width() - 8, 3), color);
        }
    }
}

QSize SheetTabs::minimumSizeHint() const
{
    QSize size = QTabBar::minimumSizeHint();
    size.setWidth(std::min(size.width(), sizeHint().width()));
    return size;
}

SheetTabBar::SheetTabBar(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    m_tabs = new SheetTabs(this);
    m_tabs->setShape(QTabBar::RoundedSouth);
    m_tabs->setDocumentMode(true);
    m_tabs->setDrawBase(false);
    m_tabs->setMovable(true);
    m_tabs->setExpanding(false);
    m_tabs->setUsesScrollButtons(true);
    m_tabs->setElideMode(Qt::ElideNone);
    m_tabs->setContextMenuPolicy(Qt::CustomContextMenu);
    m_tabs->setAccessibleName(i18nc("@info:whatsthis accessible name", "Sheet tabs"));
    layout->addWidget(m_tabs, 1);

    m_add = new QToolButton(this);
    m_add->setAutoRaise(true);
    m_add->setIcon(QIcon::fromTheme(QStringLiteral("list-add")));
    m_add->setToolTip(i18nc("@info:tooltip", "New sheet (Shift+F11)"));
    m_add->setAccessibleName(i18nc("@action:button", "New sheet"));
    layout->addWidget(m_add);

    connect(m_add, &QToolButton::clicked, this, &SheetTabBar::addSheetRequested);
    connect(m_tabs, &QTabBar::currentChanged, this, [this](int index) {
        if (!m_rebuilding && index >= 0 && index < m_tabSheets.size()) {
            Q_EMIT sheetActivated(m_tabSheets[index]);
        }
    });
    connect(m_tabs, &QTabBar::tabBarDoubleClicked, this, [this](int index) {
        if (index >= 0 && index < m_tabSheets.size()) {
            Q_EMIT renameRequested(m_tabSheets[index]);
        }
    });
    connect(m_tabs, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        const int index = m_tabs->tabAt(pos);
        if (index >= 0 && index < m_tabSheets.size()) {
            m_tabs->setCurrentIndex(index);
            Q_EMIT contextMenuRequested(m_tabSheets[index], m_tabs->mapToGlobal(pos));
        }
    });
    connect(m_tabs, &QTabBar::tabMoved, this, [this](int from, int to) {
        if (m_rebuilding || !m_workbook) {
            return;
        }
        Sheet *moved = m_tabSheets.takeAt(from);
        m_tabSheets.insert(to, moved);
        // Translate the tab position into a workbook index (hidden sheets are not shown).
        Sheet *after = to > 0 ? m_tabSheets[to - 1] : nullptr;
        int target = after ? m_workbook->indexOf(after) : 0;
        if (after && m_workbook->indexOf(moved) > target) {
            target += 1;
        }
        QMetaObject::invokeMethod(
            this,
            [this, moved, target] {
                Q_EMIT sheetMoved(moved, target);
            },
            Qt::QueuedConnection);
    });
}

void SheetTabBar::setWorkbook(Workbook *workbook)
{
    m_workbook = workbook;
    rebuild();
}

void SheetTabBar::rebuild()
{
    if (!m_workbook) {
        return;
    }
    m_rebuilding = true;
    Sheet *current = sheetAt(m_tabs->currentIndex());
    while (m_tabs->count() > 0) {
        m_tabs->removeTab(0);
    }
    m_tabSheets.clear();
    for (int i = 0; i < m_workbook->sheetCount(); ++i) {
        Sheet *s = m_workbook->sheet(i);
        if (s->isHidden()) {
            continue;
        }
        const int index = m_tabs->addTab(s->name());
        m_tabs->setTabData(index, s->tabColor());
        m_tabs->setTabToolTip(index, s->name());
        m_tabSheets.append(s);
    }
    const qsizetype currentIndex = m_tabSheets.indexOf(current);
    m_tabs->setCurrentIndex(currentIndex >= 0 ? int(currentIndex) : 0);
    m_rebuilding = false;
}

void SheetTabBar::setCurrentSheet(Sheet *sheet)
{
    const qsizetype index = m_tabSheets.indexOf(sheet);
    if (index >= 0 && index != m_tabs->currentIndex()) {
        m_rebuilding = true;
        m_tabs->setCurrentIndex(int(index));
        m_rebuilding = false;
    }
}

Sheet *SheetTabBar::sheetAt(int tabIndex) const
{
    return tabIndex >= 0 && tabIndex < m_tabSheets.size() ? m_tabSheets[tabIndex] : nullptr;
}
