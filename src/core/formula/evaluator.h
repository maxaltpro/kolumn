/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef FORMULA_EVALUATOR_H
#define FORMULA_EVALUATOR_H

#include "parser.h"

#include <KLazyLocalizedString>

#include <QDate>

#include <functional>
#include <optional>

class Sheet;
class Workbook;

namespace Formula
{

/**
 * The result of evaluating a sub-expression: a scalar, a reference to a cell
 * range, or an inline array constant.
 */
struct Operand {
    enum class Kind {
        Scalar,
        Reference,
        Array,
    };
    Kind kind = Kind::Scalar;
    Value value;
    Sheet *sheet = nullptr;
    CellRange range;
    QList<Value> array;
    int arrayColumns = 0;

    static Operand scalar(const Value &v)
    {
        Operand o;
        o.value = v;
        return o;
    }
};

/**
 * Two-dimensional view onto an argument (reference or array), with whole
 * column/row references clipped to the used area of the sheet.
 */
class Matrix
{
public:
    int rows() const
    {
        return m_rows;
    }
    int columns() const
    {
        return m_columns;
    }
    Value at(int row, int column) const;
    bool isValid() const
    {
        return m_valid;
    }

private:
    friend class FunctionContext;
    bool m_valid = false;
    int m_rows = 0;
    int m_columns = 0;
    Workbook *m_workbook = nullptr;
    Sheet *m_sheet = nullptr;
    CellRange m_range;
    const QList<Value> *m_array = nullptr;
    Value m_scalar;
};

class Evaluator;

/**
 * Argument access for built-in functions.
 */
class FunctionContext
{
public:
    FunctionContext(Evaluator &evaluator, const Node &call);

    int count() const;
    bool isMissing(int index) const;
    /// Evaluates argument @p index (cached).
    const Operand &operand(int index);
    /// The argument as a single value (implicit intersection for ranges).
    Value scalar(int index);
    /// The argument as a 2-D matrix (scalars become 1×1).
    Matrix matrix(int index);

    /**
     * Calls @p fn for every value of the argument. For references, only
     * non-empty cells are visited and @p direct is false; for scalars and
     * array elements @p direct is true. Return false from @p fn to stop.
     */
    void forEachValue(int index, const std::function<bool(const Value &value, bool direct)> &fn);

    /**
     * Collects numbers from all arguments following SUM/AVERAGE semantics.
     * Returns an error value if an error was encountered, otherwise empty.
     */
    Value collectNumbers(QList<double> &numbers, bool includeTextAndLogicalInRefs = false);

    Workbook *workbook() const;
    Sheet *sheet() const;
    CellPosition position() const;

private:
    Evaluator &m_evaluator;
    const Node &m_call;
    QList<std::optional<Operand>> m_cache;
};

using FunctionImpl = Value (*)(FunctionContext &);

struct FunctionInfo {
    enum class Category {
        Financial,
        Logical,
        Text,
        DateTime,
        LookupReference,
        MathTrig,
        Statistical,
        Information,
    };
    const char *name;
    FunctionImpl impl;
    int minArgs;
    int maxArgs; ///< -1 = unlimited
    Category category;
    const char *syntax;
    KLazyLocalizedString description;
    bool volatileFunction = false;
};

/// All built-in functions, sorted by name.
const QList<FunctionInfo> &functions();
const FunctionInfo *findFunction(const QString &upperCaseName);
/// Functions that OOXML stores with the "_xlfn." prefix.
bool isFutureFunction(const QString &upperCaseName);

/**
 * Evaluates parsed formulas in the context of a cell.
 */
class Evaluator
{
public:
    Evaluator(Workbook *workbook, Sheet *sheet, int row, int column);

    Value evaluate(const Node &node);
    Operand evaluateOperand(const Node &node);
    /// Converts an operand into a single value (implicit intersection).
    Value toScalar(const Operand &operand) const;

    Workbook *workbook() const
    {
        return m_workbook;
    }
    Sheet *sheet() const
    {
        return m_sheet;
    }
    CellPosition position() const
    {
        return {m_row, m_column};
    }

    /// Compares two values the way spreadsheet comparison operators do (<0, 0, >0).
    static int compare(const Value &a, const Value &b);

private:
    Value binary(const QString &op, const Value &a, const Value &b) const;

    Workbook *m_workbook;
    Sheet *m_sheet;
    int m_row;
    int m_column;
};

/// Converts between spreadsheet serial numbers and dates.
QDate serialToDate(double serial, bool date1904 = false);
double dateToSerial(const QDate &date, bool date1904 = false);

} // namespace Formula

#endif // FORMULA_EVALUATOR_H
