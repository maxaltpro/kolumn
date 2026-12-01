/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef SETTINGSDIALOG_H
#define SETTINGSDIALOG_H

#include <KConfigDialog>

/**
 * File ▸ Options. Widgets named "kcfg_<Entry>" are bound to KolumnSettings
 * automatically by KConfigDialog.
 */
class SettingsDialog : public KConfigDialog
{
    Q_OBJECT

public:
    explicit SettingsDialog(QWidget *parent);

    static constexpr const char *Name = "settings";

protected:
    void showEvent(QShowEvent *event) override;

private:
    bool m_initialSizeSet = false;
};

#endif // SETTINGSDIALOG_H
