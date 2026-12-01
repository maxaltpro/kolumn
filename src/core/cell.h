/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CELL_H
#define CELL_H

#include "cellreference.h"
#include "formula/parser.h"
#include "value.h"

/**
 * The stored content of one cell.
 *
 * A cell holds either a constant (in @c value) or a formula, in which case
 * @c value caches the most recent result. Formulas are stored in Microsoft Excel A1
 * syntax with English function names and without the leading "=".
 */
struct Cell {
    QString formula;
    Value value;
    int styleId = 0;

    // Evaluation cache — not part of the cell's identity.
    mutable Formula::NodePtr parsed;
    mutable quint32 generation = 0;

    /**
     * The result stored in the file this cell was loaded from. It is used
     * instead of Kolumn's own result when Kolumn cannot evaluate the formula
     * (unknown function, unsupported syntax, undefined name → #NAME?) and
     * always for array formulas, so opening and saving never destroys values
     * computed by Microsoft Excel or LibreOffice. Editing the cell discards it.
     */
    Value fileValue;
    bool hasFileValue = false;
    bool preferFileValue = false; ///< array formulas: Kolumn evaluates them as ordinary formulas
    /// For array formulas from a file: the range the array covers, written back on save
    /// so Microsoft Excel/LibreOffice keep evaluating it as an array formula.
    CellRange arrayRange;
    /// An array formula whose inputs changed: Kolumn cannot evaluate it, so it shows #VALUE!.
    bool arrayInvalidated = false;

    bool hasFormula() const
    {
        return !formula.isEmpty();
    }
    bool isEmpty() const
    {
        return formula.isEmpty() && value.isEmpty() && styleId == 0;
    }
    bool hasContent() const
    {
        return !formula.isEmpty() || !value.isEmpty();
    }

    /// The text shown in the formula bar: "=SUM(A1:A3)" or the constant.
    QString inputText() const;

    friend bool operator==(const Cell &a, const Cell &b)
    {
        return a.formula == b.formula && a.value == b.value && a.styleId == b.styleId;
    }
};

#endif // CELL_H
