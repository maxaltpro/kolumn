/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FORMULA_TOKENIZER_H
#define FORMULA_TOKENIZER_H

#include "core/cellreference.h"
#include "core/value.h"

#include <QList>
#include <QString>

namespace Formula
{

/**
 * A lexical token of a formula in Microsoft Excel (A1) syntax.
 *
 * Tokens keep enough information to be serialised back losslessly, which is
 * what reference rewriting (copy/paste, row insertion, sheet renaming) and
 * format conversion (OOXML ↔ OpenFormula) are built upon.
 */
struct Token {
    enum class Type {
        Number,
        String,
        Boolean,
        Error,
        Reference,
        Function, ///< A name directly followed by "(" (the paren is a separate token).
        Name, ///< A defined name or unknown identifier.
        Operator,
        OpenParen,
        CloseParen,
        Separator, ///< Argument separator ","
        ArrayOpen,
        ArrayClose,
        ArrayRowSeparator, ///< ";" inside an array constant
        Whitespace,
        Invalid,
    };

    enum class ReferenceKind {
        Cell,
        Range,
        Columns,
        Rows,
    };

    Type type = Type::Invalid;
    QString text; ///< Operator/function/name text, string contents, or original source text.
    double number = 0.0;
    Value::Error error = Value::Error::None;

    // Reference data
    ReferenceKind referenceKind = ReferenceKind::Cell;
    bool hasSheet = false;
    QString sheet;
    CellPosition first;
    CellPosition second; ///< Equal to first for single cells.
    bool absoluteRow1 = false;
    bool absoluteColumn1 = false;
    bool absoluteRow2 = false;
    bool absoluteColumn2 = false;
    bool referenceError = false; ///< e.g. "Sheet1!#REF!"

    /// The referenced area (whole rows/columns are expanded to the grid limits).
    CellRange range() const;

    /// Serialises this token back to Microsoft Excel syntax.
    QString toString() const;
};

using TokenList = QList<Token>;

/**
 * Splits a formula (without the leading "=") into tokens.
 * Never fails: unrecognised characters produce Invalid tokens.
 */
TokenList tokenize(const QString &formula);

/// Concatenates the serialised tokens.
QString serialize(const TokenList &tokens);

/**
 * Shifts the relative parts of all references by the given offset, as happens
 * when a formula is copied to another cell. References moved off the grid
 * become #REF!.
 */
QString translate(const QString &formula, int rowOffset, int columnOffset);

/**
 * Adjusts references after rows or columns were inserted (count > 0) or
 * removed (count < 0) at @p at in @p targetSheet. @p formulaSheet is the sheet
 * holding the formula (references without a sheet prefix refer to it).
 */
QString
adjustForStructureChange(const QString &formula, const QString &formulaSheet, const QString &targetSheet, Qt::Orientation orientation, int at, int count);

/// Rewrites references to a renamed sheet.
QString renameSheet(const QString &formula, const QString &oldName, const QString &newName);

/// Marks every reference to @p sheetName as #REF! (used when a sheet is deleted).
QString invalidateSheet(const QString &formula, const QString &sheetName);

} // namespace Formula

#endif // FORMULA_TOKENIZER_H
