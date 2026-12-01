/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef PASTESPECIALDIALOG_H
#define PASTESPECIALDIALOG_H

#include "gui/clipboard.h"

#include <QDialog>

class QButtonGroup;
class QCheckBox;

/**
 * Paste Special (Ctrl+Alt+V).
 */
class PasteSpecialDialog : public QDialog
{
    Q_OBJECT

public:
    explicit PasteSpecialDialog(QWidget *parent = nullptr);

    Clipboard::PasteMode mode() const;
    bool transpose() const;

private:
    QButtonGroup *m_group;
    QCheckBox *m_transpose;
};

#endif // PASTESPECIALDIALOG_H
