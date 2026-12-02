/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef AUTOFILTER_H
#define AUTOFILTER_H

#include "cellreference.h"
#include "value.h"

#include <QList>
#include <QMap>
#include <QStringList>

/**
 * One condition of a custom filter ("is greater than 5", "begins with a").
 * As in Microsoft Excel's file format, the text operators are Equal and NotEqual
 * with wildcards: "a*" begins with, "*a" ends with, "*a*" contains.
 */
struct FilterCriterion {
    enum class Operator {
        Equal,
        NotEqual,
        GreaterThan,
        GreaterThanOrEqual,
        LessThan,
        LessThanOrEqual,
    };
    Operator op = Operator::Equal;
    /// A number (as text, with a decimal point) or text with the wildcards ? * and ~.
    QString value;

    bool matches(const Value &cellValue, const QString &displayText) const;

    friend bool operator==(const FilterCriterion &a, const FilterCriterion &b) = default;
};

/// A year, month or day ticked in a date column's filter list.
struct FilterDateGroup {
    enum class Grouping {
        Year,
        Month,
        Day,
    };
    Grouping grouping = Grouping::Day;
    int year = 0;
    int month = 1;
    int day = 1;

    friend bool operator==(const FilterDateGroup &a, const FilterDateGroup &b) = default;
};

/**
 * The filter of one column: either the values ticked in the list, or up to two
 * custom conditions joined by And or Or.
 */
struct FilterColumn {
    enum class Type {
        Values,
        Custom,
    };
    Type type = Type::Values;

    // Values: rows whose displayed text is one of these are shown (case-insensitive).
    QStringList values;
    bool blanks = false;
    QList<FilterDateGroup> dateGroups;

    // Custom
    QList<FilterCriterion> criteria;
    bool matchAll = false; ///< And (true) or Or (false)

    bool matches(const Value &cellValue, const QString &displayText, bool date1904) const;

    friend bool operator==(const FilterColumn &a, const FilterColumn &b) = default;
};

/**
 * A sheet's AutoFilter: a range whose first row holds the headers (with the
 * drop-down buttons), and the filters of its columns.
 */
struct AutoFilter {
    CellRange range;
    /// Keyed by the column's offset from the range's left edge.
    QMap<int, FilterColumn> columns;

    bool isValid() const
    {
        return range.isValid();
    }
    bool isFiltered() const
    {
        return !columns.isEmpty();
    }
    /// The filter of sheet column @p column, or nullptr.
    const FilterColumn *columnFilter(int column) const;

    friend bool operator==(const AutoFilter &a, const AutoFilter &b) = default;
};

namespace Filter
{
/// Matches @p text against @p pattern with Microsoft Excel's wildcards (? * ~), ignoring case.
bool wildcardMatch(const QString &pattern, const QString &text);
}

#endif // AUTOFILTER_H
