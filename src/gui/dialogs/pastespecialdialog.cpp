/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "pastespecialdialog.h"

#include <KLocalizedString>

#include <QButtonGroup>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QGroupBox>
#include <QRadioButton>
#include <QVBoxLayout>

PasteSpecialDialog::PasteSpecialDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(i18nc("@title:window", "Paste Special"));
    auto *layout = new QVBoxLayout(this);
    auto *box = new QGroupBox(i18nc("@title:group", "Paste"), this);
    auto *boxLayout = new QVBoxLayout(box);
    m_group = new QButtonGroup(this);
    const QList<QPair<Clipboard::PasteMode, QString>> modes = {
        {Clipboard::PasteMode::All, i18nc("@option:radio paste special", "&All")},
        {Clipboard::PasteMode::Formulas, i18nc("@option:radio paste special", "&Formulas")},
        {Clipboard::PasteMode::Values, i18nc("@option:radio paste special", "&Values")},
        {Clipboard::PasteMode::Formats, i18nc("@option:radio paste special", "Forma&ts")},
        {Clipboard::PasteMode::AllExceptBorders, i18nc("@option:radio paste special", "All e&xcept borders")},
    };
    for (const auto &m : modes) {
        auto *radio = new QRadioButton(m.second, box);
        m_group->addButton(radio, int(m.first));
        boxLayout->addWidget(radio);
    }
    m_group->button(int(Clipboard::PasteMode::All))->setChecked(true);
    layout->addWidget(box);
    m_transpose = new QCheckBox(i18nc("@option:check", "Transpos&e"), this);
    layout->addWidget(m_transpose);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
}

Clipboard::PasteMode PasteSpecialDialog::mode() const
{
    return Clipboard::PasteMode(m_group->checkedId());
}

bool PasteSpecialDialog::transpose() const
{
    return m_transpose->isChecked();
}
