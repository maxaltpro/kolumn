/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef INPUTPARSER_H
#define INPUTPARSER_H

#include "value.h"

#include <QLocale>
#include <QString>

/**
 * Interprets text typed into a cell the way Microsoft Excel does: formulas, numbers
 * (using the desktop locale's separators), percentages, currency amounts,
 * dates, times, booleans, error literals, and apostrophe-prefixed text.
 */
namespace InputParser
{

struct Result {
    QString formula; ///< Without the leading "=", empty for constants.
    Value value;
    /// A number format to apply if the cell still has the General format
    /// (e.g. "0%" after typing "15%").
    QString suggestedFormat;
};

Result parse(const QString &text, const QLocale &locale = QLocale(), bool date1904 = false);

} // namespace InputParser

#endif // INPUTPARSER_H
