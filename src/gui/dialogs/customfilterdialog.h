/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CUSTOMFILTERDIALOG_H
#define CUSTOMFILTERDIALOG_H

#include "core/autofilter.h"

#include <QDialog>

class QComboBox;
class QRadioButton;

/**
 * Microsoft Excel's Custom AutoFilter dialog: up to two conditions on one column,
 * joined by And or Or.
 */
class CustomFilterDialog : public QDialog
{
    Q_OBJECT

public:
    /// The comparisons offered; the text ones become wildcard patterns.
    enum Comparison {
        None,
        Equals,
        DoesNotEqual,
        GreaterThan,
        GreaterThanOrEqual,
        LessThan,
        LessThanOrEqual,
        BeginsWith,
        DoesNotBeginWith,
        EndsWith,
        DoesNotEndWith,
        Contains,
        DoesNotContain,
    };

    /**
     * @p values are offered in the value boxes. @p numberFormat is the column's
     * number format: dates are shown and typed as dates, stored as numbers.
     */
    CustomFilterDialog(const QString &columnName, const QStringList &values, const QString &numberFormat, bool date1904, QWidget *parent = nullptr);

    /// Shows @p filter's conditions (a custom filter).
    void setFilter(const FilterColumn &filter);
    /// Starts with these comparisons and empty values.
    void setComparisons(Comparison first, Comparison second = None, bool matchAll = true);

    /// The custom filter; without conditions if nothing was entered.
    FilterColumn filter() const;

private:
    FilterCriterion criterion(Comparison comparison, const QString &text) const;
    QString displayValue(const QString &stored) const;

    QComboBox *m_comparison[2];
    QComboBox *m_value[2];
    QRadioButton *m_and;
    QRadioButton *m_or;
    QString m_numberFormat;
    bool m_date1904;
};

#endif // CUSTOMFILTERDIALOG_H
