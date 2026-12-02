/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "sortdialog.h"

#include <KLocalizedString>

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

SortDialog::SortDialog(Workbook *workbook, Sheet *sheet, const CellRange &range, bool hasHeader, int firstColumn, QWidget *parent)
    : QDialog(parent)
    , m_workbook(workbook)
    , m_sheet(sheet)
    , m_range(range)
{
    setWindowTitle(i18nc("@title:window", "Sort"));
    auto *layout = new QVBoxLayout(this);

    auto *top = new QHBoxLayout;
    m_add = new QPushButton(QIcon::fromTheme(QStringLiteral("list-add")), i18nc("@action:button", "&Add Level"), this);
    m_delete = new QPushButton(QIcon::fromTheme(QStringLiteral("list-remove")), i18nc("@action:button", "&Delete Level"), this);
    m_copy = new QPushButton(QIcon::fromTheme(QStringLiteral("edit-copy")), i18nc("@action:button", "&Copy Level"), this);
    m_up = new QPushButton(QIcon::fromTheme(QStringLiteral("go-up")), QString(), this);
    m_up->setToolTip(i18nc("@info:tooltip", "Move Up"));
    m_up->setAccessibleName(m_up->toolTip());
    m_down = new QPushButton(QIcon::fromTheme(QStringLiteral("go-down")), QString(), this);
    m_down->setToolTip(i18nc("@info:tooltip", "Move Down"));
    m_down->setAccessibleName(m_down->toolTip());
    m_header = new QCheckBox(i18nc("@option:check", "My data has &headers"), this);
    m_header->setChecked(hasHeader);
    for (QPushButton *button : {m_add, m_delete, m_copy, m_up, m_down}) {
        button->setAutoDefault(false);
        top->addWidget(button);
    }
    top->addStretch(1);
    top->addWidget(m_header);
    layout->addLayout(top);

    m_table = new QTableWidget(0, 3, this);
    m_table->setHorizontalHeaderLabels({i18nc("@title:column", "Column"), i18nc("@title:column", "Sort On"), i18nc("@title:column", "Order")});
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_table->verticalHeader()->hide();
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setMinimumSize(560, 220);
    layout->addWidget(m_table);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);

    m_levels.append({std::clamp(firstColumn, range.left, range.right), true});

    const auto current = [this] {
        return std::clamp(m_table->currentRow(), 0, int(m_levels.size()) - 1);
    };
    connect(m_add, &QPushButton::clicked, this, [this] {
        // The next column that isn't sorted by yet.
        int column = m_range.left;
        for (int c = m_range.left; c <= m_range.right; ++c) {
            const bool used = std::any_of(m_levels.cbegin(), m_levels.cend(), [c](const Workbook::SortKey &k) {
                return k.column == c;
            });
            if (!used) {
                column = c;
                break;
            }
        }
        m_levels.append({column, true});
        rebuild();
        m_table->setCurrentCell(int(m_levels.size()) - 1, 0);
    });
    connect(m_delete, &QPushButton::clicked, this, [this, current] {
        const int row = current();
        m_levels.removeAt(row);
        rebuild();
        m_table->setCurrentCell(std::min(row, int(m_levels.size()) - 1), 0);
    });
    connect(m_copy, &QPushButton::clicked, this, [this, current] {
        const int row = current();
        m_levels.insert(row + 1, m_levels.at(row));
        rebuild();
        m_table->setCurrentCell(row + 1, 0);
    });
    connect(m_up, &QPushButton::clicked, this, [this, current] {
        const int row = current();
        m_levels.swapItemsAt(row, row - 1);
        rebuild();
        m_table->setCurrentCell(row - 1, 0);
    });
    connect(m_down, &QPushButton::clicked, this, [this, current] {
        const int row = current();
        m_levels.swapItemsAt(row, row + 1);
        rebuild();
        m_table->setCurrentCell(row + 1, 0);
    });
    connect(m_header, &QCheckBox::toggled, this, &SortDialog::rebuild);
    connect(m_table, &QTableWidget::currentCellChanged, this, &SortDialog::updateButtons);
    rebuild();
    m_table->setCurrentCell(0, 0);
}

QString SortDialog::columnLabel(int column) const
{
    if (m_header->isChecked()) {
        const QString text = m_workbook->displayText(m_sheet, m_range.top, column);
        if (!text.isEmpty()) {
            return text;
        }
    }
    return i18nc("@item:inlistbox a sheet column", "Column %1", CellReference::columnName(column));
}

QStringList SortDialog::orderLabels(int column) const
{
    // Named after what the column holds, as in Microsoft Excel.
    const int first = m_range.top + (m_header->isChecked() ? 1 : 0);
    switch (m_workbook->columnKind(m_sheet, CellRange(first, column, m_range.bottom, column))) {
    case Workbook::ColumnKind::Number:
        return {i18nc("@item:inlistbox sort order", "Smallest to Largest"), i18nc("@item:inlistbox sort order", "Largest to Smallest")};
    case Workbook::ColumnKind::Date:
        return {i18nc("@item:inlistbox sort order", "Oldest to Newest"), i18nc("@item:inlistbox sort order", "Newest to Oldest")};
    case Workbook::ColumnKind::Text:
        break;
    }
    return {i18nc("@item:inlistbox sort order", "A to Z"), i18nc("@item:inlistbox sort order", "Z to A")};
}

void SortDialog::rebuild()
{
    const int selected = m_table->currentRow();
    m_table->setRowCount(0);
    m_table->setRowCount(int(m_levels.size()));
    for (int row = 0; row < m_levels.size(); ++row) {
        auto *column = new QComboBox(m_table);
        for (int c = m_range.left; c <= m_range.right; ++c) {
            column->addItem(columnLabel(c), c);
        }
        column->setCurrentIndex(m_levels.at(row).column - m_range.left);
        column->setAccessibleName(row == 0 ? i18nc("@info:whatsthis accessible name", "Sort by") : i18nc("@info:whatsthis accessible name", "Then by"));
        auto *sortOn = new QComboBox(m_table);
        sortOn->addItem(i18nc("@item:inlistbox what to sort on", "Cell Values"));
        sortOn->setAccessibleName(i18nc("@info:whatsthis accessible name", "Sort on"));
        auto *order = new QComboBox(m_table);
        order->addItems(orderLabels(m_levels.at(row).column));
        order->setCurrentIndex(m_levels.at(row).ascending ? 0 : 1);
        order->setAccessibleName(i18nc("@info:whatsthis accessible name", "Order"));
        m_table->setCellWidget(row, 0, column);
        m_table->setCellWidget(row, 1, sortOn);
        m_table->setCellWidget(row, 2, order);
        connect(column, &QComboBox::activated, this, [this, row, column, order] {
            m_levels[row].column = column->currentData().toInt();
            const int index = order->currentIndex();
            order->clear();
            order->addItems(orderLabels(m_levels.at(row).column));
            order->setCurrentIndex(index);
            m_table->setCurrentCell(row, 0);
        });
        connect(order, &QComboBox::activated, this, [this, row](int index) {
            m_levels[row].ascending = index == 0;
            m_table->setCurrentCell(row, 0);
        });
    }
    if (selected >= 0 && selected < m_levels.size()) {
        m_table->setCurrentCell(selected, 0);
    }
    updateButtons();
}

void SortDialog::updateButtons()
{
    const int row = m_table->currentRow();
    m_add->setEnabled(m_levels.size() < MaxLevels);
    m_copy->setEnabled(row >= 0 && m_levels.size() < MaxLevels);
    m_delete->setEnabled(row >= 0 && m_levels.size() > 1);
    m_up->setEnabled(row > 0);
    m_down->setEnabled(row >= 0 && row < m_levels.size() - 1);
}

QList<Workbook::SortKey> SortDialog::keys() const
{
    return m_levels;
}

bool SortDialog::hasHeader() const
{
    return m_header->isChecked();
}
