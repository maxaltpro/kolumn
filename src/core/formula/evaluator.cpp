/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "evaluator.h"

#include "core/sheet.h"
#include "core/workbook.h"

#include <QDate>

#include <cmath>

namespace Formula
{

// ---- Dates ----

QDate serialToDate(double serial, bool date1904)
{
    const qint64 days = qint64(std::floor(serial));
    if (date1904) {
        return QDate(1904, 1, 1).addDays(days);
    }
    // Microsoft Excel's 1900 system counts the non-existent 29 Feb 1900 (serial 60).
    if (days < 60) {
        return QDate(1899, 12, 31).addDays(days);
    }
    return QDate(1899, 12, 30).addDays(days);
}

double dateToSerial(const QDate &date, bool date1904)
{
    if (date1904) {
        return QDate(1904, 1, 1).daysTo(date);
    }
    const qint64 days = QDate(1899, 12, 30).daysTo(date);
    return days < 61 ? days - 1 : days;
}

// ---- Matrix ----

Value Matrix::at(int row, int column) const
{
    if (m_array) {
        const qsizetype index = qsizetype(row) * m_columns + column;
        return index < m_array->size() ? m_array->at(index) : Value();
    }
    if (m_sheet) {
        return m_workbook->cellValue(m_sheet, m_range.top + row, m_range.left + column);
    }
    return m_scalar;
}

// ---- FunctionContext ----

FunctionContext::FunctionContext(Evaluator &evaluator, const Node &call)
    : m_evaluator(evaluator)
    , m_call(call)
{
    m_cache.resize(qsizetype(call.children.size()));
}

int FunctionContext::count() const
{
    return int(m_call.children.size());
}

bool FunctionContext::isMissing(int index) const
{
    return index >= count() || m_call.children[index]->kind == Node::Kind::Missing;
}

const Operand &FunctionContext::operand(int index)
{
    if (!m_cache[index].has_value()) {
        m_cache[index] = m_evaluator.evaluateOperand(*m_call.children[index]);
    }
    return *m_cache[index];
}

Value FunctionContext::scalar(int index)
{
    if (index >= count()) {
        return Value();
    }
    return m_evaluator.toScalar(operand(index));
}

Matrix FunctionContext::matrix(int index)
{
    Matrix m;
    if (index >= count()) {
        return m;
    }
    const Operand &op = operand(index);
    m.m_valid = true;
    m.m_workbook = m_evaluator.workbook();
    switch (op.kind) {
    case Operand::Kind::Scalar:
        m.m_rows = m.m_columns = 1;
        m.m_scalar = op.value;
        break;
    case Operand::Kind::Array:
        m.m_array = &op.array;
        m.m_columns = op.arrayColumns;
        m.m_rows = op.arrayColumns > 0 ? int(op.array.size() / op.arrayColumns) : 0;
        break;
    case Operand::Kind::Reference: {
        m.m_sheet = op.sheet;
        m.m_range = op.range;
        // Clip whole rows/columns to the used area to avoid scanning a million empty cells.
        const CellRange used = op.sheet->usedRange();
        int bottom = op.range.bottom;
        int right = op.range.right;
        if (op.range.rowCount() == SheetLimits::MaxRows || op.range.rowCount() > 65536) {
            bottom = used.isValid() ? std::min(bottom, std::max(used.bottom, op.range.top)) : op.range.top;
        }
        if (op.range.columnCount() == SheetLimits::MaxColumns || op.range.columnCount() > 4096) {
            right = used.isValid() ? std::min(right, std::max(used.right, op.range.left)) : op.range.left;
        }
        m.m_rows = bottom - op.range.top + 1;
        m.m_columns = right - op.range.left + 1;
        break;
    }
    }
    return m;
}

void FunctionContext::forEachValue(int index, const std::function<bool(const Value &, bool)> &fn)
{
    const Operand &op = operand(index);
    switch (op.kind) {
    case Operand::Kind::Scalar:
        fn(op.value, true);
        return;
    case Operand::Kind::Array:
        for (const Value &v : op.array) {
            if (!fn(v, true)) {
                return;
            }
        }
        return;
    case Operand::Kind::Reference: {
        Workbook *wb = m_evaluator.workbook();
        // Visit in row-major order for deterministic results (e.g. first error wins).
        QList<CellPosition> positions;
        op.sheet->forEachCellIn(op.range, [&](int row, int column, const Cell &cell) {
            if (cell.hasContent()) {
                positions.append({row, column});
            }
        });
        std::sort(positions.begin(), positions.end(), [](const CellPosition &a, const CellPosition &b) {
            return a.row != b.row ? a.row < b.row : a.column < b.column;
        });
        for (const CellPosition &pos : std::as_const(positions)) {
            if (!fn(wb->cellValue(op.sheet, pos.row, pos.column), false)) {
                return;
            }
        }
        return;
    }
    }
}

Value FunctionContext::collectNumbers(QList<double> &numbers, bool includeTextAndLogicalInRefs)
{
    Value error;
    for (int i = 0; i < count() && error.isEmpty(); ++i) {
        if (isMissing(i)) {
            continue;
        }
        forEachValue(i, [&](const Value &v, bool direct) {
            switch (v.type()) {
            case Value::Type::Error:
                error = v;
                return false;
            case Value::Type::Number:
                numbers.append(v.asNumber());
                break;
            case Value::Type::Boolean:
                if (direct || includeTextAndLogicalInRefs) {
                    numbers.append(v.asNumber());
                }
                break;
            case Value::Type::Text:
                if (direct) {
                    bool ok = false;
                    const double n = v.toNumber(&ok);
                    if (!ok) {
                        error = Value::error(Value::Error::Value);
                        return false;
                    }
                    numbers.append(n);
                } else if (includeTextAndLogicalInRefs) {
                    numbers.append(0.0);
                }
                break;
            case Value::Type::Empty:
                break;
            }
            return true;
        });
    }
    return error;
}

Workbook *FunctionContext::workbook() const
{
    return m_evaluator.workbook();
}

Sheet *FunctionContext::sheet() const
{
    return m_evaluator.sheet();
}

CellPosition FunctionContext::position() const
{
    return m_evaluator.position();
}

// ---- Evaluator ----

Evaluator::Evaluator(Workbook *workbook, Sheet *sheet, int row, int column)
    : m_workbook(workbook)
    , m_sheet(sheet)
    , m_row(row)
    , m_column(column)
{
}

Value Evaluator::evaluate(const Node &node)
{
    return toScalar(evaluateOperand(node));
}

Value Evaluator::toScalar(const Operand &operand) const
{
    switch (operand.kind) {
    case Operand::Kind::Scalar:
        return operand.value;
    case Operand::Kind::Array:
        return operand.array.isEmpty() ? Value() : operand.array.first();
    case Operand::Kind::Reference: {
        const CellRange &r = operand.range;
        if (r.isSingleCell()) {
            return m_workbook->cellValue(operand.sheet, r.top, r.left);
        }
        // Implicit intersection
        if (r.left == r.right && m_row >= r.top && m_row <= r.bottom) {
            return m_workbook->cellValue(operand.sheet, m_row, r.left);
        }
        if (r.top == r.bottom && m_column >= r.left && m_column <= r.right) {
            return m_workbook->cellValue(operand.sheet, r.top, m_column);
        }
        return Value::error(Value::Error::Value);
    }
    }
    return Value();
}

Operand Evaluator::evaluateOperand(const Node &node)
{
    switch (node.kind) {
    case Node::Kind::Constant:
        return Operand::scalar(node.constant);
    case Node::Kind::Missing:
        return Operand::scalar(Value());
    case Node::Kind::Invalid:
        return Operand::scalar(Value::error(Value::Error::Name));
    case Node::Kind::Name:
        return Operand::scalar(Value::error(Value::Error::Name));
    case Node::Kind::Reference: {
        const Token &ref = node.reference;
        if (ref.referenceError) {
            return Operand::scalar(Value::error(Value::Error::Reference));
        }
        Sheet *target = ref.hasSheet ? m_workbook->sheetByName(ref.sheet) : m_sheet;
        if (!target) {
            return Operand::scalar(Value::error(Value::Error::Reference));
        }
        Operand op;
        op.kind = Operand::Kind::Reference;
        op.sheet = target;
        op.range = ref.range();
        return op;
    }
    case Node::Kind::Array: {
        Operand op;
        op.kind = Operand::Kind::Array;
        op.arrayColumns = node.arrayColumns;
        for (const auto &child : node.children) {
            op.array.append(child->constant);
        }
        return op;
    }
    case Node::Kind::Negate: {
        const Value v = evaluate(*node.children[0]);
        if (v.isError()) {
            return Operand::scalar(v);
        }
        bool ok = false;
        const double n = v.toNumber(&ok);
        return Operand::scalar(ok ? Value::number(-n) : Value::error(Value::Error::Value));
    }
    case Node::Kind::Percent: {
        const Value v = evaluate(*node.children[0]);
        if (v.isError()) {
            return Operand::scalar(v);
        }
        bool ok = false;
        const double n = v.toNumber(&ok);
        return Operand::scalar(ok ? Value::number(n / 100.0) : Value::error(Value::Error::Value));
    }
    case Node::Kind::Binary: {
        const Value a = evaluate(*node.children[0]);
        const Value b = evaluate(*node.children[1]);
        return Operand::scalar(binary(node.text, a, b));
    }
    case Node::Kind::Function: {
        const FunctionInfo *info = findFunction(node.text);
        if (!info) {
            return Operand::scalar(Value::error(Value::Error::Name));
        }
        const int argc = int(node.children.size());
        if (argc < info->minArgs || (info->maxArgs >= 0 && argc > info->maxArgs)) {
            return Operand::scalar(Value::error(Value::Error::Value));
        }
        FunctionContext context(*this, node);
        return Operand::scalar(info->impl(context));
    }
    }
    return Operand::scalar(Value());
}

int Evaluator::compare(const Value &a, const Value &b)
{
    // Microsoft Excel ordering: numbers < text < booleans; empty compares as 0 or "".
    auto rank = [](const Value &v) {
        switch (v.type()) {
        case Value::Type::Number:
            return 0;
        case Value::Type::Text:
            return 1;
        case Value::Type::Boolean:
            return 2;
        default:
            return 0;
        }
    };
    Value left = a;
    Value right = b;
    if (left.isEmpty()) {
        left = right.isText() ? Value::text(QString()) : right.isBoolean() ? Value::boolean(false) : Value::number(0);
    }
    if (right.isEmpty()) {
        right = left.isText() ? Value::text(QString()) : left.isBoolean() ? Value::boolean(false) : Value::number(0);
    }
    const int ra = rank(left);
    const int rb = rank(right);
    if (ra != rb) {
        return ra < rb ? -1 : 1;
    }
    if (left.isText()) {
        return QString::compare(left.asText(), right.asText(), Qt::CaseInsensitive);
    }
    const double x = left.asNumber();
    const double y = right.asNumber();
    return x < y ? -1 : (x > y ? 1 : 0);
}

Value Evaluator::binary(const QString &op, const Value &a, const Value &b) const
{
    if (a.isError()) {
        return a;
    }
    if (b.isError()) {
        return b;
    }
    if (op == u"&") {
        return Value::text(a.toText() + b.toText());
    }
    if (op == u"=" || op == u"<>" || op == u"<" || op == u">" || op == u"<=" || op == u">=") {
        const int c = compare(a, b);
        bool result = false;
        if (op == u"=") {
            result = c == 0;
        } else if (op == u"<>") {
            result = c != 0;
        } else if (op == u"<") {
            result = c < 0;
        } else if (op == u">") {
            result = c > 0;
        } else if (op == u"<=") {
            result = c <= 0;
        } else {
            result = c >= 0;
        }
        return Value::boolean(result);
    }

    bool okA = false;
    bool okB = false;
    const double x = a.toNumber(&okA);
    const double y = b.toNumber(&okB);
    if (!okA || !okB) {
        return Value::error(Value::Error::Value);
    }
    if (op == u"+") {
        return Value::number(x + y);
    }
    if (op == u"-") {
        return Value::number(x - y);
    }
    if (op == u"*") {
        return Value::number(x * y);
    }
    if (op == u"/") {
        if (y == 0.0) {
            return Value::error(Value::Error::DivisionByZero);
        }
        return Value::number(x / y);
    }
    if (op == u"^") {
        if (x == 0.0 && y == 0.0) {
            return Value::error(Value::Error::Number);
        }
        return Value::number(std::pow(x, y));
    }
    return Value::error(Value::Error::Value);
}

} // namespace Formula
