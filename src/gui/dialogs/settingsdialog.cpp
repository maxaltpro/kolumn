/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "settingsdialog.h"

#include "gui/document.h"
#include "kolumnsettings.h"

#include <KLocalizedString>

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QScrollBar>
#include <QSpinBox>

SettingsDialog::SettingsDialog(QWidget *parent)
    : KConfigDialog(parent, QString::fromLatin1(Name), KolumnSettings::self())
{
    setFaceType(KPageDialog::List);

    // General
    {
        auto *page = new QWidget;
        auto *form = new QFormLayout(page);
        auto *userName = new QLineEdit(page);
        userName->setObjectName(QStringLiteral("kcfg_UserName"));
        // Empty means "use the account's name", shown as the placeholder, so it never goes stale.
        userName->setPlaceholderText(Document::accountName());
        userName->setClearButtonEnabled(true);
        userName->setToolTip(
            i18nc("@info:tooltip", "Stored as the author of the workbooks you create and save. Leave empty to use the name of your user account."));
        form->addRow(i18nc("@label:textbox", "Author name:"), userName);
        auto *sheets = new QSpinBox(page);
        sheets->setObjectName(QStringLiteral("kcfg_DefaultSheetCount"));
        form->addRow(i18nc("@label:spinbox", "Sheets in new workbooks:"), sheets);
        auto *systemFont = new QCheckBox(i18nc("@option:check", "Show default text in the system font"), page);
        systemFont->setObjectName(QStringLiteral("kcfg_UseSystemFont"));
        systemFont->setToolTip(i18nc("@info:tooltip",
                                     "Cells that use the workbook's default font (such as Calibri) are displayed in the font chosen in System Settings. "
                                     "The original font name is kept when saving."));
        form->addRow(QString(), systemFont);
        auto *startScreen = new QCheckBox(i18nc("@option:check", "Show the welcome page when Kolumn starts"), page);
        startScreen->setObjectName(QStringLiteral("kcfg_ShowStartScreen"));
        form->addRow(QString(), startScreen);
        addPage(page, i18nc("@title:tab", "General"), QStringLiteral("configure"));
    }

    // Formulas & editing
    {
        auto *page = new QWidget;
        auto *form = new QFormLayout(page);
        auto *move = new QCheckBox(i18nc("@option:check", "After pressing Enter, move selection"), page);
        move->setObjectName(QStringLiteral("kcfg_MoveAfterEnter"));
        form->addRow(move);
        auto *direction = new QComboBox(page);
        direction->setObjectName(QStringLiteral("kcfg_MoveAfterEnterDirection"));
        direction->addItems(
            {i18nc("@item direction", "Down"), i18nc("@item direction", "Right"), i18nc("@item direction", "Up"), i18nc("@item direction", "Left")});
        form->addRow(i18nc("@label:listbox", "Direction:"), direction);
        auto *tips = new QCheckBox(i18nc("@option:check", "Show function ScreenTips while typing formulas"), page);
        tips->setObjectName(QStringLiteral("kcfg_ShowFormulaTooltips"));
        form->addRow(tips);
        addPage(page, i18nc("@title:tab", "Formulas"), QStringLiteral("code-function"));
    }

    // Save
    {
        auto *page = new QWidget;
        auto *form = new QFormLayout(page);
        auto *format = new QComboBox(page);
        format->setObjectName(QStringLiteral("kcfg_DefaultFormat"));
        format->addItems({i18nc("@item file format", "Microsoft Excel Workbook (*.xlsx)"), i18nc("@item file format", "OpenDocument Spreadsheet (*.ods)")});
        form->addRow(i18nc("@label:listbox", "Save files in this format:"), format);
        auto *recover = new QCheckBox(i18nc("@option:check", "Save AutoRecover information"), page);
        recover->setObjectName(QStringLiteral("kcfg_AutoRecoverEnabled"));
        form->addRow(recover);
        auto *interval = new QSpinBox(page);
        interval->setObjectName(QStringLiteral("kcfg_AutoRecoverInterval"));
        interval->setSuffix(i18nc("@item:valuesuffix", " minutes"));
        form->addRow(i18nc("@label:spinbox", "Every:"), interval);
        addPage(page, i18nc("@title:tab", "Save"), QStringLiteral("document-save"));
    }

    // Desktop integration
    {
        auto *page = new QWidget;
        auto *form = new QFormLayout(page);
        auto *tray = new QCheckBox(i18nc("@option:check", "Show an icon in the system tray"), page);
        tray->setObjectName(QStringLiteral("kcfg_ShowTrayIcon"));
        form->addRow(tray);
        auto *notify = new QCheckBox(i18nc("@option:check", "Notify me about events while Kolumn is in the background"), page);
        notify->setObjectName(QStringLiteral("kcfg_NotifyWhenInBackground"));
        form->addRow(notify);
        auto *watch = new QCheckBox(i18nc("@option:check", "Warn when an open file is changed by another program"), page);
        watch->setObjectName(QStringLiteral("kcfg_WatchFilesForChanges"));
        form->addRow(watch);
        auto *hint = new QLabel(
            i18nc("@info",
                  "Fonts, colors, icons and keyboard shortcuts follow your System Settings. Notification sounds and popups can be configured there too."),
            page);
        hint->setWordWrap(true);
        form->addRow(hint);
        addPage(page, i18nc("@title:tab", "Integration"), QStringLiteral("preferences-desktop"));
    }
}

void SettingsDialog::showEvent(QShowEvent *event)
{
    // The layout has run by now, but nothing is on screen yet: grow the dialog
    // so the list of sections fits without scrolling.
    if (!m_initialSizeSet) {
        m_initialSizeSet = true;
        if (auto *list = pageWidget()->findChild<QListView *>(QString(), Qt::FindDirectChildrenOnly)) {
            int needed = 2 * list->frameWidth();
            for (int row = 0; row < list->model()->rowCount(); ++row) {
                needed += list->sizeHintForRow(row) + 2 * list->spacing();
            }
            const int missing = needed - list->height();
            if (missing > 0) {
                resize(width(), height() + missing);
            }
        }
    }
    KConfigDialog::showEvent(event);
}
