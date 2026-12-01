/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "findreplacedialog.h"

#include "core/sheet.h"

#include <KLocalizedString>

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTabBar>
#include <QTreeWidget>
#include <QVBoxLayout>

FindReplaceDialog::FindReplaceDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(i18nc("@title:window", "Find and Replace"));
    setModal(false);

    auto *layout = new QVBoxLayout(this);
    m_tabs = new QTabBar(this);
    m_tabs->addTab(i18nc("@title:tab", "Fin&d"));
    m_tabs->addTab(i18nc("@title:tab", "Re&place"));
    m_tabs->setDocumentMode(true);
    layout->addWidget(m_tabs);

    auto *fields = new QGridLayout;
    auto *findLabel = new QLabel(i18nc("@label:textbox", "Fi&nd what:"), this);
    m_find = new QLineEdit(this);
    m_find->setClearButtonEnabled(true);
    m_find->setToolTip(i18nc("@info:tooltip", "Use * for any characters, ? for one character, and ~ before * or ? to find them literally."));
    findLabel->setBuddy(m_find);
    fields->addWidget(findLabel, 0, 0);
    fields->addWidget(m_find, 0, 1);
    m_replaceLabel = new QLabel(i18nc("@label:textbox", "R&eplace with:"), this);
    m_replace = new QLineEdit(this);
    m_replace->setClearButtonEnabled(true);
    m_replaceLabel->setBuddy(m_replace);
    fields->addWidget(m_replaceLabel, 1, 0);
    fields->addWidget(m_replace, 1, 1);
    layout->addLayout(fields);

    m_options = new QWidget(this);
    auto *optionsLayout = new QGridLayout(m_options);
    optionsLayout->setContentsMargins(0, 0, 0, 0);
    m_within = new QComboBox(m_options);
    m_within->addItems({i18nc("@item search scope", "Sheet"), i18nc("@item search scope", "Workbook")});
    m_searchOrder = new QComboBox(m_options);
    m_searchOrder->addItems({i18nc("@item search order", "By Rows"), i18nc("@item search order", "By Columns")});
    m_lookIn = new QComboBox(m_options);
    m_lookIn->addItems({i18nc("@item search in", "Formulas"), i18nc("@item search in", "Values")});
    auto addRow = [optionsLayout, this](int row, const QString &label, QWidget *field) {
        auto *l = new QLabel(label, m_options);
        l->setBuddy(field);
        optionsLayout->addWidget(l, row, 0);
        optionsLayout->addWidget(field, row, 1);
    };
    addRow(0, i18nc("@label:listbox", "W&ithin:"), m_within);
    addRow(1, i18nc("@label:listbox", "&Search:"), m_searchOrder);
    addRow(2, i18nc("@label:listbox", "&Look in:"), m_lookIn);
    m_matchCase = new QCheckBox(i18nc("@option:check", "Match &case"), m_options);
    m_entireCell = new QCheckBox(i18nc("@option:check", "Match entire cell c&ontents"), m_options);
    optionsLayout->addWidget(m_matchCase, 0, 2);
    optionsLayout->addWidget(m_entireCell, 1, 2);
    optionsLayout->setColumnStretch(3, 1);
    m_options->hide();
    layout->addWidget(m_options);

    auto *buttons = new QHBoxLayout;
    m_optionsButton = new QPushButton(i18nc("@action:button", "Op&tions ▸"), this);
    m_optionsButton->setCheckable(true);
    connect(m_optionsButton, &QPushButton::toggled, this, [this](bool on) {
        m_options->setVisible(on);
        m_optionsButton->setText(on ? i18nc("@action:button", "Op&tions ▾") : i18nc("@action:button", "Op&tions ▸"));
        adjustSize();
    });
    buttons->addWidget(m_optionsButton);
    buttons->addStretch(1);
    m_replaceAllButton = new QPushButton(i18nc("@action:button", "Replace &All"), this);
    m_replaceButton = new QPushButton(i18nc("@action:button", "&Replace"), this);
    auto *findAll = new QPushButton(i18nc("@action:button", "Find A&ll"), this);
    auto *findNext = new QPushButton(i18nc("@action:button", "&Find Next"), this);
    findNext->setDefault(true);
    auto *close = new QPushButton(i18nc("@action:button", "Close"), this);
    for (QPushButton *b : {m_replaceAllButton, m_replaceButton, findAll, findNext, close}) {
        buttons->addWidget(b);
    }
    layout->addLayout(buttons);

    m_results = new QTreeWidget(this);
    m_results->setHeaderLabels({i18nc("@title:column", "Sheet"), i18nc("@title:column", "Cell"), i18nc("@title:column", "Value")});
    m_results->setRootIsDecorated(false);
    m_results->setUniformRowHeights(true);
    m_results->header()->setStretchLastSection(true);
    m_results->hide();
    layout->addWidget(m_results, 1);
    m_status = new QLabel(this);
    layout->addWidget(m_status);

    connect(m_tabs, &QTabBar::currentChanged, this, [this](int index) {
        setReplaceMode(index == 1);
    });
    connect(findNext, &QPushButton::clicked, this, [this] {
        Q_EMIT findNextRequested(false);
    });
    connect(findAll, &QPushButton::clicked, this, &FindReplaceDialog::findAllRequested);
    connect(m_replaceButton, &QPushButton::clicked, this, &FindReplaceDialog::replaceRequested);
    connect(m_replaceAllButton, &QPushButton::clicked, this, &FindReplaceDialog::replaceAllRequested);
    connect(close, &QPushButton::clicked, this, &QDialog::close);
    // The desktop's single/double-click setting applies through itemActivated.
    connect(m_results, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem *item) {
        const int index = item->data(0, Qt::UserRole).toInt();
        if (index >= 0 && index < m_matches.size()) {
            Q_EMIT matchActivated(m_matches[index]);
        }
    });
    setReplaceMode(false);
    resize(560, sizeHint().height());
}

void FindReplaceDialog::setReplaceMode(bool replace)
{
    m_replaceLabel->setVisible(replace);
    m_replace->setVisible(replace);
    m_replaceButton->setVisible(replace);
    m_replaceAllButton->setVisible(replace);
    adjustSize();
}

void FindReplaceDialog::showFind()
{
    m_tabs->setCurrentIndex(0);
    setReplaceMode(false);
    show();
    raise();
    activateWindow();
    m_find->setFocus();
    m_find->selectAll();
}

void FindReplaceDialog::showReplace()
{
    m_tabs->setCurrentIndex(1);
    setReplaceMode(true);
    show();
    raise();
    activateWindow();
    m_find->setFocus();
    m_find->selectAll();
}

Search::Options FindReplaceDialog::options() const
{
    Search::Options o;
    o.pattern = m_find->text();
    o.matchCase = m_matchCase->isChecked();
    o.entireCell = m_entireCell->isChecked();
    o.byColumns = m_searchOrder->currentIndex() == 1;
    // Replacing always works on what the user typed (formulas), as in Microsoft Excel.
    o.inFormulas = m_tabs->currentIndex() == 1 || m_lookIn->currentIndex() == 0;
    o.wholeWorkbook = m_within->currentIndex() == 1;
    return o;
}

QString FindReplaceDialog::replacement() const
{
    return m_replace->text();
}

void FindReplaceDialog::setResults(const QList<Search::Match> &matches)
{
    m_matches = matches;
    m_results->clear();
    for (int i = 0; i < matches.size(); ++i) {
        auto *item = new QTreeWidgetItem(m_results, {matches[i].sheet->name(), matches[i].position.toString(), matches[i].text});
        item->setData(0, Qt::UserRole, i);
    }
    m_results->setVisible(true);
    setStatus(i18ncp("@info:status", "%1 cell found", "%1 cells found", int(matches.size())));
}

void FindReplaceDialog::setStatus(const QString &text)
{
    m_status->setText(text);
}
