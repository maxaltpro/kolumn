/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "trayicon.h"

#include "kolumnsettings.h"

#include <KConfigGroup>
#include <KLocalizedString>
#include <KSharedConfig>
#include <KStatusNotifierItem>

#include <QApplication>
#include <QMenu>
#include <QUrl>

TrayIcon *TrayIcon::instance()
{
    static TrayIcon *s_instance = new TrayIcon;
    return s_instance;
}

TrayIcon::TrayIcon()
    : QObject(qApp)
{
}

void TrayIcon::updateFromSettings()
{
    if (!KolumnSettings::showTrayIcon()) {
        delete m_item;
        return;
    }
    if (m_item) {
        rebuildMenu();
        return;
    }
    m_item = new KStatusNotifierItem(QStringLiteral("pro.maxalt.kolumn"), this);
    m_item->setCategory(KStatusNotifierItem::ApplicationStatus);
    // Theme-provided icon: icon themes can supply their own "pro.maxalt.kolumn".
    m_item->setIconByName(QStringLiteral("pro.maxalt.kolumn"));
    m_item->setTitle(i18nc("@title", "Kolumn"));
    m_item->setToolTip(QStringLiteral("pro.maxalt.kolumn"), i18nc("@info:tooltip", "Kolumn"), i18nc("@info:tooltip", "Spreadsheets"));
    m_item->setStatus(KStatusNotifierItem::Passive);
    m_item->setStandardActionsEnabled(true);
    rebuildMenu();
}

void TrayIcon::rebuildMenu()
{
    auto *menu = new QMenu;
    menu->addAction(QIcon::fromTheme(QStringLiteral("document-new")), i18nc("@action:inmenu", "New Workbook"), this, &TrayIcon::newWorkbookRequested);
    menu->addAction(QIcon::fromTheme(QStringLiteral("document-open")), i18nc("@action:inmenu", "Open…"), this, &TrayIcon::openRequested);
    m_item->setContextMenu(menu); // takes ownership
}

void TrayIcon::setNeedsAttention(const QString &reason)
{
    if (!m_item) {
        return;
    }
    m_item->setStatus(KStatusNotifierItem::NeedsAttention);
    m_item->setToolTipSubTitle(reason);
}

void TrayIcon::clearAttention()
{
    if (!m_item) {
        return;
    }
    m_item->setStatus(KStatusNotifierItem::Passive);
    m_item->setToolTipSubTitle(i18nc("@info:tooltip", "Spreadsheets"));
}
