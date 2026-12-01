/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "insertfunctiondialog.h"

#include "core/formula/evaluator.h"

#include <KLocalizedString>

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>

using Formula::FunctionInfo;

QString InsertFunctionDialog::categoryName(int category)
{
    switch (FunctionInfo::Category(category)) {
    case FunctionInfo::Category::Financial:
        return i18nc("@item function category", "Financial");
    case FunctionInfo::Category::Logical:
        return i18nc("@item function category", "Logical");
    case FunctionInfo::Category::Text:
        return i18nc("@item function category", "Text");
    case FunctionInfo::Category::DateTime:
        return i18nc("@item function category", "Date & Time");
    case FunctionInfo::Category::LookupReference:
        return i18nc("@item function category", "Lookup & Reference");
    case FunctionInfo::Category::MathTrig:
        return i18nc("@item function category", "Math & Trig");
    case FunctionInfo::Category::Statistical:
        return i18nc("@item function category", "Statistical");
    case FunctionInfo::Category::Information:
        return i18nc("@item function category", "Information");
    }
    return QString();
}

InsertFunctionDialog::InsertFunctionDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(i18nc("@title:window", "Insert Function"));
    auto *layout = new QVBoxLayout(this);
    auto *form = new QFormLayout;
    m_search = new QLineEdit(this);
    m_search->setPlaceholderText(i18nc("@info:placeholder", "Type a brief description of what you want to do"));
    m_search->setClearButtonEnabled(true);
    form->addRow(i18nc("@label:textbox", "Search for a function:"), m_search);
    m_category = new QComboBox(this);
    m_category->addItem(i18nc("@item function category", "All"), -1);
    for (int c = 0; c <= int(FunctionInfo::Category::Information); ++c) {
        m_category->addItem(categoryName(c), c);
    }
    form->addRow(i18nc("@label:listbox", "Or select a category:"), m_category);
    layout->addLayout(form);

    m_list = new QListWidget(this);
    layout->addWidget(m_list, 1);
    m_syntax = new QLabel(this);
    m_syntax->setTextFormat(Qt::PlainText);
    QFont bold = m_syntax->font();
    bold.setBold(true);
    m_syntax->setFont(bold);
    layout->addWidget(m_syntax);
    m_description = new QLabel(this);
    m_description->setWordWrap(true);
    m_description->setMinimumHeight(m_description->fontMetrics().height() * 3);
    m_description->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    layout->addWidget(m_description);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);

    connect(m_search, &QLineEdit::textChanged, this, &InsertFunctionDialog::refill);
    connect(m_category, &QComboBox::currentIndexChanged, this, &InsertFunctionDialog::refill);
    connect(m_list, &QListWidget::currentTextChanged, this, [this](const QString &name) {
        const FunctionInfo *info = Formula::findFunction(name);
        m_syntax->setText(info ? QString::fromUtf8(info->syntax) : QString());
        m_description->setText(info ? info->description.toString() : QString());
    });
    connect(m_list, &QListWidget::itemDoubleClicked, this, &QDialog::accept);
    refill();
    resize(520, 480);
}

void InsertFunctionDialog::setCategory(int category)
{
    m_category->setCurrentIndex(m_category->findData(category));
}

void InsertFunctionDialog::refill()
{
    const QString query = m_search->text().trimmed();
    const int category = m_category->currentData().toInt();
    m_list->clear();
    for (const FunctionInfo &f : Formula::functions()) {
        if (category >= 0 && int(f.category) != category) {
            continue;
        }
        const QString name = QString::fromLatin1(f.name);
        if (!query.isEmpty() && !name.contains(query, Qt::CaseInsensitive) && !f.description.toString().contains(query, Qt::CaseInsensitive)) {
            continue;
        }
        m_list->addItem(name);
    }
    if (m_list->count() > 0) {
        m_list->setCurrentRow(0);
    }
}

QString InsertFunctionDialog::selectedFunction() const
{
    return m_list->currentItem() ? m_list->currentItem()->text() : QString();
}
