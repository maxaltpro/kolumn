/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FILTERPOPUP_H
#define FILTERPOPUP_H

#include "core/workbook.h"

#include <QFrame>

class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QPushButton;

/**
 * The drop-down of a filter header cell, as in Microsoft Excel: sorting, clearing
 * the column's filter, the custom filters, and the list of the column's values
 * with a search box.
 */
class FilterPopup : public QFrame
{
    Q_OBJECT

public:
    /// Microsoft Excel lists at most this many different values.
    static constexpr int MaxValues = 10000;

    FilterPopup(Workbook *workbook, Sheet *sheet, int column, QWidget *parent = nullptr);

    /// Shows the popup under the header cell at @p cell (global coordinates).
    void popup(const QRect &cell);

    /// The values listed, in order (for tests); blanks are the empty string, last.
    QStringList listedValues() const;
    /// Ticks exactly these values (for tests).
    void setCheckedValues(const QStringList &values);
    /// What OK would apply: a values filter, or std::nullopt when everything is ticked.
    std::optional<FilterColumn> chosenFilter() const;

Q_SIGNALS:
    void sortRequested(bool ascending);
    void clearRequested();
    /// One of the custom filters was picked: CustomFilterDialog comparisons, or (None, None) for the current filter.
    void customRequested(int first, int second, bool matchAll);
    void filterChosen(const FilterColumn &filter);

protected:
    void keyPressEvent(QKeyEvent *event) override;

private:
    void accept();
    void updateSelectAll();
    void applySearch(const QString &text);

    Workbook *m_workbook;
    Sheet *m_sheet;
    int m_column;
    QLineEdit *m_search;
    QListWidget *m_list;
    QListWidgetItem *m_selectAll = nullptr;
    QPushButton *m_ok;
    bool m_updating = false;
};

#endif // FILTERPOPUP_H
