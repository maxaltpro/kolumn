/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FORMULACONVERTER_H
#define FORMULACONVERTER_H

#include <QString>

/**
 * Translates formulas between the internal syntax (Microsoft Excel A1 syntax, English
 * function names, "," separators) and the syntaxes stored in files.
 */
namespace FormulaConverter
{

/// OOXML stores formulas in Microsoft Excel syntax with "_xlfn." prefixes for newer functions.
QString fromOoxml(const QString &formula);
QString toOoxml(const QString &formula);

/// OpenFormula (ODF): "of:=SUM([.A1:.B3];[Sheet2.C1])".
QString fromOpenFormula(const QString &formula);
QString toOpenFormula(const QString &formula);

} // namespace FormulaConverter

#endif // FORMULACONVERTER_H
