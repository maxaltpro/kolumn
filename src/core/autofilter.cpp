/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "autofilter.h"

#include "formula/evaluator.h"

#include <QDate>
#include <QRegularExpression>

bool Filter::wildcardMatch(const QString &pattern, const QString &text)
{
    QString rx;
    for (int i = 0; i < pattern.size(); ++i) {
        const QChar ch = pattern.at(i);
        if (ch == u'~' && i + 1 < pattern.size() && (pattern.at(i + 1) == u'?' || pattern.at(i + 1) == u'*' || pattern.at(i + 1) == u'~')) {
            rx += QRegularExpression::escape(QString(pattern.at(++i)));
        } else if (ch == u'?') {
            rx += u'.';
        } else if (ch == u'*') {
            rx += QStringLiteral(".*");
        } else {
            rx += QRegularExpression::escape(QString(ch));
        }
    }
    const QRegularExpression re(QRegularExpression::anchoredPattern(rx),
                                QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption
                                    | QRegularExpression::UseUnicodePropertiesOption);
    return re.match(text).hasMatch();
}

bool FilterCriterion::matches(const Value &cellValue, const QString &displayText) const
{
    const bool blankCell = cellValue.isEmpty() || (cellValue.isText() && displayText.isEmpty());
    // An empty (or single space) value stands for blank cells, as in Microsoft Excel's files.
    if (value.trimmed().isEmpty()) {
        if (op == Operator::Equal) {
            return blankCell;
        }
        if (op == Operator::NotEqual) {
            return !blankCell;
        }
        return false;
    }

    bool numeric = false;
    const double number = value.toDouble(&numeric);
    if (numeric) {
        if (!cellValue.isNumber()) {
            // Text never equals a number, and has no order relative to one.
            return op == Operator::NotEqual;
        }
        const double n = cellValue.asNumber();
        switch (op) {
        case Operator::Equal:
            return n == number;
        case Operator::NotEqual:
            return n != number;
        case Operator::GreaterThan:
            return n > number;
        case Operator::GreaterThanOrEqual:
            return n >= number;
        case Operator::LessThan:
            return n < number;
        case Operator::LessThanOrEqual:
            return n <= number;
        }
        return false;
    }

    if (op == Operator::Equal) {
        return !blankCell && Filter::wildcardMatch(value, displayText);
    }
    if (op == Operator::NotEqual) {
        return blankCell || !Filter::wildcardMatch(value, displayText);
    }
    if (!cellValue.isText()) {
        return false;
    }
    const int c = QString::compare(displayText, value, Qt::CaseInsensitive);
    switch (op) {
    case Operator::GreaterThan:
        return c > 0;
    case Operator::GreaterThanOrEqual:
        return c >= 0;
    case Operator::LessThan:
        return c < 0;
    case Operator::LessThanOrEqual:
        return c <= 0;
    default:
        return false;
    }
}

bool FilterColumn::matches(const Value &cellValue, const QString &displayText, bool date1904) const
{
    if (type == Type::Custom) {
        if (criteria.isEmpty()) {
            return true;
        }
        for (const FilterCriterion &criterion : criteria) {
            const bool match = criterion.matches(cellValue, displayText);
            if (match != matchAll) {
                return match; // Or: the first match decides; And: the first mismatch
            }
        }
        return matchAll;
    }

    if (cellValue.isEmpty() || displayText.isEmpty()) {
        return blanks;
    }
    for (const QString &v : values) {
        if (v.compare(displayText, Qt::CaseInsensitive) == 0) {
            return true;
        }
    }
    if (!dateGroups.isEmpty() && cellValue.isNumber()) {
        const QDate date = Formula::serialToDate(cellValue.asNumber(), date1904);
        for (const FilterDateGroup &g : dateGroups) {
            if (date.year() != g.year) {
                continue;
            }
            if (g.grouping == FilterDateGroup::Grouping::Year) {
                return true;
            }
            if (date.month() != g.month) {
                continue;
            }
            if (g.grouping == FilterDateGroup::Grouping::Month || date.day() == g.day) {
                return true;
            }
        }
    }
    return false;
}

const FilterColumn *AutoFilter::columnFilter(int column) const
{
    const auto it = columns.constFind(column - range.left);
    return it == columns.constEnd() ? nullptr : &it.value();
}
