/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef TRAYICON_H
#define TRAYICON_H

#include <QObject>
#include <QPointer>

class KStatusNotifierItem;

/**
 * Optional system tray presence (off by default, per the KDE HIG).
 *
 * Offers New Workbook, Open and the recent files, and switches to
 * "needs attention" when something went wrong in the background (e.g. an
 * AutoRecover failure) until a Kolumn window is activated.
 */
class TrayIcon : public QObject
{
    Q_OBJECT

public:
    static TrayIcon *instance();

    /// Creates or removes the tray item according to the settings.
    void updateFromSettings();
    void setNeedsAttention(const QString &reason);
    void clearAttention();

Q_SIGNALS:
    void newWorkbookRequested();
    void openRequested();

private:
    TrayIcon();
    void rebuildMenu();

    QPointer<KStatusNotifierItem> m_item;
};

#endif // TRAYICON_H
