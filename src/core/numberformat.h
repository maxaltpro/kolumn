/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef NUMBERFORMAT_H
#define NUMBERFORMAT_H

#include "value.h"

#include <QColor>
#include <QLocale>
#include <QString>

/**
 * Renders values through Microsoft Excel-compatible number format codes such as
 * "#,##0.00", "0%", "yyyy-mm-dd", "[Red]-0.00" or "@".
 *
 * Separators, month and day names are taken from the given locale, which the
 * application sets from the desktop's Region & Language settings.
 */
namespace NumberFormat
{

struct Result {
    QString text;
    QColor color; ///< Set when the section has a [Color] directive.
};

enum class Category {
    General,
    Number,
    Currency,
    Accounting,
    Date,
    Time,
    Percentage,
    Fraction,
    Scientific,
    Text,
    Custom,
};

Result format(const Value &value, const QString &code, const QLocale &locale = QLocale(), bool date1904 = false);

/// Classifies a format code (used by the Home ▸ Number group and by the ODS writer).
Category category(const QString &code);

/// True if the format renders numbers as dates and/or times.
bool isDateTime(const QString &code);

/// Number of decimal places in the first section (for Increase/Decrease Decimal).
int decimalPlaces(const QString &code);
/// Returns the code with the number of decimals changed by @p delta.
QString adjustDecimals(const QString &code, int delta);

// Preset codes for the Home ▸ Number format box.
QString numberCode(int decimals = 2, bool thousands = false);
QString currencyCode(const QLocale &locale, int decimals = 2);
QString accountingCode(const QLocale &locale, int decimals = 2);
QString shortDateCode(const QLocale &locale);
QString longDateCode(const QLocale &locale);
QString timeCode(const QLocale &locale);
QString percentCode(int decimals = 0);
QString scientificCode(int decimals = 2);
QString fractionCode();
QString textCode();

/// Microsoft Excel's built-in numFmtId table (ids 0–49); returns an empty string for unknown ids.
QString builtinCode(int id);
/// Reverse lookup; -1 if the code is not built in.
int builtinId(const QString &code);

/// Converts a Qt date format ("dd.MM.yyyy") into an Microsoft Excel code ("dd.mm.yyyy").
QString fromQtDateFormat(const QString &qtFormat);

} // namespace NumberFormat

#endif // NUMBERFORMAT_H
