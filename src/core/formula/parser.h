/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef FORMULA_PARSER_H
#define FORMULA_PARSER_H

#include "tokenizer.h"

#include <memory>
#include <vector>

namespace Formula
{

/**
 * A node of a parsed formula's abstract syntax tree.
 */
struct Node {
    enum class Kind {
        Constant,
        Reference,
        Negate,
        Percent,
        Binary,
        Function,
        Name,
        Missing, ///< An omitted function argument, e.g. the second in IF(A1,,2)
        Array,
        Invalid,
    };

    Kind kind = Kind::Invalid;
    Value constant;
    Token reference;
    QString text; ///< Operator for Binary, upper-case name for Function/Name.
    int arrayColumns = 0; ///< For Array: children are stored row-major.
    std::vector<std::unique_ptr<Node>> children;
};

using NodePtr = std::shared_ptr<const Node>;

/**
 * Parses a formula (without the leading "=") into an AST.
 * On a syntax error, returns a node of kind Invalid and sets @p errorMessage.
 */
NodePtr parse(const QString &formula, QString *errorMessage = nullptr);

/// Strips application prefixes such as "_xlfn." or "COM.MICROSOFT." from a function name.
QString canonicalFunctionName(const QString &name);

} // namespace Formula

#endif // FORMULA_PARSER_H
