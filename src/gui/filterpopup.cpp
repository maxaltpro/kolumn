/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "filterpopup.h"

#include "core/formula/evaluator.h"
#include "dialogs/customfilterdialog.h"

#include <KLocalizedString>

#include <QCollator>
#include <QDialogButtonBox>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPushButton>
#include <QScreen>
#include <QToolButton>
#include <QVBoxLayout>

namespace
{
QToolButton *menuButton(const QString &text, const QString &icon, QWidget *parent)
{
    auto *button = new QToolButton(parent);
    button->setText(text);
    button->setIcon(QIcon::fromTheme(icon));
    button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    button->setAutoRaise(true);
    return button;
}

/// Adds @p button at the leading edge, like a menu item (a wide tool button would centre its text).
void addLeading(QVBoxLayout *layout, QWidget *button)
{
    auto *row = new QHBoxLayout;
    row->addWidget(button);
    row->addStretch(1);
    layout->addLayout(row);
}
}

FilterPopup::FilterPopup(Workbook *workbook, Sheet *sheet, int column, QWidget *parent)
    : QFrame(parent, Qt::Popup)
    , m_workbook(workbook)
    , m_sheet(sheet)
    , m_column(column)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setFrameShape(QFrame::StyledPanel);
    const AutoFilter &filter = sheet->autoFilter();
    const CellRange data(filter.range.top + 1, column, std::min(filter.range.bottom, sheet->usedRange().bottom), column);
    const FilterColumn *current = filter.columnFilter(column);
    const Workbook::ColumnKind kind = workbook->columnKind(sheet, data);
    QString columnName = workbook->displayText(sheet, filter.range.top, column);
    if (columnName.isEmpty()) {
        columnName = i18nc("@item a sheet column", "Column %1", CellReference::columnName(column));
    }

    auto *layout = new QVBoxLayout(this);
    layout->setSpacing(2);

    // Sorting, named after what the column holds.
    const bool numbers = kind == Workbook::ColumnKind::Number;
    const bool dates = kind == Workbook::ColumnKind::Date;
    auto *ascending = menuButton(dates         ? i18nc("@action:button", "&Sort Oldest to Newest")
                                     : numbers ? i18nc("@action:button", "&Sort Smallest to Largest")
                                               : i18nc("@action:button", "&Sort A to Z"),
                                 QStringLiteral("view-sort-ascending"),
                                 this);
    auto *descending = menuButton(dates         ? i18nc("@action:button", "S&ort Newest to Oldest")
                                      : numbers ? i18nc("@action:button", "S&ort Largest to Smallest")
                                                : i18nc("@action:button", "S&ort Z to A"),
                                  QStringLiteral("view-sort-descending"),
                                  this);
    connect(ascending, &QToolButton::clicked, this, [this] {
        close();
        Q_EMIT sortRequested(true);
    });
    connect(descending, &QToolButton::clicked, this, [this] {
        close();
        Q_EMIT sortRequested(false);
    });
    addLeading(layout, ascending);
    addLeading(layout, descending);

    auto *separator = new QFrame(this);
    separator->setFrameShape(QFrame::HLine);
    layout->addWidget(separator);

    auto *clear = menuButton(i18nc("@action:button %1 is a column heading", "&Clear Filter From \"%1\"", columnName), QStringLiteral("edit-clear"), this);
    clear->setEnabled(current != nullptr);
    connect(clear, &QToolButton::clicked, this, [this] {
        close();
        Q_EMIT clearRequested();
    });
    addLeading(layout, clear);

    // Text, Number or Date Filters: shortcuts into the Custom AutoFilter dialog.
    auto *custom = menuButton(dates         ? i18nc("@action:button", "Date &Filters")
                                  : numbers ? i18nc("@action:button", "Number &Filters")
                                            : i18nc("@action:button", "Text &Filters"),
                              QStringLiteral("view-filter"),
                              this);
    auto *menu = new QMenu(custom);
    using C = CustomFilterDialog::Comparison;
    const auto add = [&](const QString &text, C first, C second = C::None) {
        connect(menu->addAction(text), &QAction::triggered, this, [this, first, second] {
            close();
            Q_EMIT customRequested(int(first), int(second), true);
        });
    };
    if (dates) {
        add(i18nc("@action:inmenu date filter", "&Equals…"), C::Equals);
        add(i18nc("@action:inmenu date filter", "&Before…"), C::LessThan);
        add(i18nc("@action:inmenu date filter", "&After…"), C::GreaterThan);
        add(i18nc("@action:inmenu date filter", "Bet&ween…"), C::GreaterThanOrEqual, C::LessThanOrEqual);
    } else if (numbers) {
        add(i18nc("@action:inmenu number filter", "&Equals…"), C::Equals);
        add(i18nc("@action:inmenu number filter", "Does &Not Equal…"), C::DoesNotEqual);
        add(i18nc("@action:inmenu number filter", "&Greater Than…"), C::GreaterThan);
        add(i18nc("@action:inmenu number filter", "Greater Than &Or Equal To…"), C::GreaterThanOrEqual);
        add(i18nc("@action:inmenu number filter", "&Less Than…"), C::LessThan);
        add(i18nc("@action:inmenu number filter", "Less Than Or E&qual To…"), C::LessThanOrEqual);
        add(i18nc("@action:inmenu number filter", "Bet&ween…"), C::GreaterThanOrEqual, C::LessThanOrEqual);
    } else {
        add(i18nc("@action:inmenu text filter", "&Equals…"), C::Equals);
        add(i18nc("@action:inmenu text filter", "Does &Not Equal…"), C::DoesNotEqual);
        add(i18nc("@action:inmenu text filter", "Begins W&ith…"), C::BeginsWith);
        add(i18nc("@action:inmenu text filter", "Ends Wi&th…"), C::EndsWith);
        add(i18nc("@action:inmenu text filter", "Cont&ains…"), C::Contains);
        add(i18nc("@action:inmenu text filter", "&Does Not Contain…"), C::DoesNotContain);
    }
    menu->addSeparator();
    add(i18nc("@action:inmenu", "Custom &Filter…"), C::None);
    custom->setMenu(menu);
    custom->setPopupMode(QToolButton::InstantPopup);
    addLeading(layout, custom);

    m_search = new QLineEdit(this);
    m_search->setPlaceholderText(i18nc("@info:placeholder", "Search"));
    m_search->setClearButtonEnabled(true);
    m_search->addAction(QIcon::fromTheme(QStringLiteral("search")), QLineEdit::LeadingPosition);
    m_search->setAccessibleName(i18nc("@info:whatsthis accessible name", "Search the values"));
    layout->addWidget(m_search);

    m_list = new QListWidget(this);
    m_list->setAccessibleName(i18nc("@info:whatsthis accessible name", "Values to show"));
    m_list->setMinimumSize(240, 200);
    layout->addWidget(m_list, 1);

    // The column's values in the rows the other columns' filters let through.
    struct Entry {
        QString text;
        Value value;
        bool checked = false;
    };
    QHash<QString, int> index; // case-folded text → entry
    QList<Entry> entries;
    bool hasBlanks = false;
    bool blanksChecked = false;
    for (int r = data.top; r <= data.bottom; ++r) {
        bool shownByOthers = true;
        for (auto it = filter.columns.cbegin(); shownByOthers && it != filter.columns.cend(); ++it) {
            const int other = filter.range.left + it.key();
            if (other != column) {
                shownByOthers = it.value().matches(workbook->cellValue(sheet, r, other), workbook->displayText(sheet, r, other), workbook->date1904());
            }
        }
        if (!shownByOthers) {
            continue;
        }
        const QString text = workbook->displayText(sheet, r, column);
        const bool checked = !sheet->isRowHidden(r);
        if (text.isEmpty()) {
            hasBlanks = true;
            blanksChecked |= checked;
            continue;
        }
        const QString key = text.toCaseFolded();
        const auto it = index.constFind(key);
        if (it != index.constEnd()) {
            entries[it.value()].checked |= checked;
        } else if (entries.size() < MaxValues) {
            index.insert(key, int(entries.size()));
            entries.append({text, workbook->cellValue(sheet, r, column), checked});
        }
    }
    // Numbers (and dates) in their order, then text alphabetically.
    QCollator collator;
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    collator.setNumericMode(true);
    std::sort(entries.begin(), entries.end(), [&collator](const Entry &a, const Entry &b) {
        if (a.value.isNumber() != b.value.isNumber()) {
            return a.value.isNumber();
        }
        if (a.value.isNumber()) {
            return a.value.asNumber() < b.value.asNumber();
        }
        return collator.compare(a.text, b.text) < 0;
    });

    const auto addItem = [this](const QString &label, const QVariant &value, bool checked) {
        auto *item = new QListWidgetItem(label, m_list);
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable | Qt::ItemIsSelectable);
        item->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
        item->setData(Qt::UserRole, value);
        return item;
    };
    m_selectAll = addItem(i18nc("@item:inlistbox tick or untick all values", "(Select All)"), QVariant(), true);
    for (const Entry &entry : std::as_const(entries)) {
        addItem(entry.text, entry.text, entry.checked);
    }
    if (hasBlanks) {
        addItem(i18nc("@item:inlistbox the empty cells of a column", "(Blanks)"), QString(), blanksChecked);
    }

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    m_ok = buttons->button(QDialogButtonBox::Ok);
    connect(buttons, &QDialogButtonBox::accepted, this, &FilterPopup::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QWidget::close);
    layout->addWidget(buttons);

    connect(m_list, &QListWidget::itemChanged, this, [this](QListWidgetItem *item) {
        if (m_updating) {
            return;
        }
        if (item == m_selectAll) {
            // Ticks or unticks everything listed (the search results, while searching).
            m_updating = true;
            const Qt::CheckState state = item->checkState() == Qt::Unchecked ? Qt::Unchecked : Qt::Checked;
            for (int i = 1; i < m_list->count(); ++i) {
                if (!m_list->item(i)->isHidden()) {
                    m_list->item(i)->setCheckState(state);
                }
            }
            m_updating = false;
        }
        updateSelectAll();
    });
    connect(m_search, &QLineEdit::textChanged, this, &FilterPopup::applySearch);
    updateSelectAll();
    m_search->setFocus();
}

void FilterPopup::popup(const QRect &cell)
{
    adjustSize();
    QPoint pos(cell.left(), cell.bottom() + 1);
    if (const QScreen *screen = QGuiApplication::screenAt(cell.center())) {
        const QRect available = screen->availableGeometry();
        pos.setX(std::clamp(pos.x(), available.left(), std::max(available.left(), available.right() - width())));
        if (pos.y() + height() > available.bottom()) {
            pos.setY(std::max(available.top(), cell.top() - height()));
        }
    }
    move(pos);
    show();
}

void FilterPopup::applySearch(const QString &text)
{
    // Searching lists the matches, ticked; OK then shows only those.
    m_updating = true;
    for (int i = 1; i < m_list->count(); ++i) {
        QListWidgetItem *item = m_list->item(i);
        const bool match = text.isEmpty() || item->text().contains(text, Qt::CaseInsensitive);
        item->setHidden(!match);
        if (!text.isEmpty()) {
            item->setCheckState(match ? Qt::Checked : Qt::Unchecked);
        }
    }
    m_updating = false;
    updateSelectAll();
}

void FilterPopup::updateSelectAll()
{
    int shown = 0;
    int checked = 0;
    for (int i = 1; i < m_list->count(); ++i) {
        if (!m_list->item(i)->isHidden()) {
            ++shown;
            checked += m_list->item(i)->checkState() == Qt::Checked ? 1 : 0;
        }
    }
    m_updating = true;
    m_selectAll->setCheckState(checked == 0 ? Qt::Unchecked : checked == shown ? Qt::Checked : Qt::PartiallyChecked);
    m_updating = false;
    m_ok->setEnabled(checked > 0); // a filter that hides everything isn't allowed
}

QStringList FilterPopup::listedValues() const
{
    QStringList values;
    for (int i = 1; i < m_list->count(); ++i) {
        values.append(m_list->item(i)->data(Qt::UserRole).toString());
    }
    return values;
}

void FilterPopup::setCheckedValues(const QStringList &values)
{
    for (int i = 1; i < m_list->count(); ++i) {
        QListWidgetItem *item = m_list->item(i);
        item->setCheckState(values.contains(item->data(Qt::UserRole).toString()) ? Qt::Checked : Qt::Unchecked);
    }
}

std::optional<FilterColumn> FilterPopup::chosenFilter() const
{
    FilterColumn column;
    bool all = true;
    for (int i = 1; i < m_list->count(); ++i) {
        const QListWidgetItem *item = m_list->item(i);
        if (item->isHidden() || item->checkState() != Qt::Checked) {
            all = false;
            continue;
        }
        const QString value = item->data(Qt::UserRole).toString();
        if (value.isEmpty()) {
            column.blanks = true;
        } else {
            column.values.append(value);
        }
    }
    if (all) {
        return std::nullopt;
    }
    return column;
}

void FilterPopup::accept()
{
    if (!m_ok->isEnabled()) {
        return;
    }
    const std::optional<FilterColumn> chosen = chosenFilter();
    close();
    if (chosen) {
        Q_EMIT filterChosen(*chosen);
    } else {
        Q_EMIT clearRequested();
    }
}

void FilterPopup::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        close();
    } else if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        accept();
    } else {
        QFrame::keyPressEvent(event);
    }
}
