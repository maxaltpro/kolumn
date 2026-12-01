/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "evaluator.h"

#include "core/numberformat.h"
#include "core/sheet.h"
#include "core/workbook.h"

#include <QDate>
#include <QDateTime>
#include <QRandomGenerator>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>
#include <numeric>

namespace Formula
{
namespace
{

using Cat = FunctionInfo::Category;

Value err(Value::Error e)
{
    return Value::error(e);
}

/// Fetches argument @p i as a number. Returns false and sets @p error on failure.
bool number(FunctionContext &ctx, int i, double &out, Value &error)
{
    const Value v = ctx.scalar(i);
    if (v.isError()) {
        error = v;
        return false;
    }
    bool ok = false;
    out = v.toNumber(&ok);
    if (!ok) {
        error = err(Value::Error::Value);
        return false;
    }
    return true;
}

bool optionalNumber(FunctionContext &ctx, int i, double &out, double fallback, Value &error)
{
    if (ctx.isMissing(i)) {
        out = fallback;
        return true;
    }
    return number(ctx, i, out, error);
}

bool text(FunctionContext &ctx, int i, QString &out, Value &error)
{
    const Value v = ctx.scalar(i);
    if (v.isError()) {
        error = v;
        return false;
    }
    out = v.toText();
    return true;
}

bool boolean(FunctionContext &ctx, int i, bool &out, Value &error)
{
    const Value v = ctx.scalar(i);
    if (v.isError()) {
        error = v;
        return false;
    }
    bool ok = false;
    out = v.toBoolean(&ok);
    if (!ok) {
        error = err(Value::Error::Value);
        return false;
    }
    return true;
}

#define NUM(var, index)                                                                                                                                        \
    double var = 0.0;                                                                                                                                          \
    {                                                                                                                                                          \
        Value e_;                                                                                                                                              \
        if (!number(ctx, index, var, e_))                                                                                                                      \
            return e_;                                                                                                                                         \
    }
#define OPTNUM(var, index, fallback)                                                                                                                           \
    double var = 0.0;                                                                                                                                          \
    {                                                                                                                                                          \
        Value e_;                                                                                                                                              \
        if (!optionalNumber(ctx, index, var, fallback, e_))                                                                                                    \
            return e_;                                                                                                                                         \
    }
#define TEXT(var, index)                                                                                                                                       \
    QString var;                                                                                                                                               \
    {                                                                                                                                                          \
        Value e_;                                                                                                                                              \
        if (!text(ctx, index, var, e_))                                                                                                                        \
            return e_;                                                                                                                                         \
    }

// ---- Criteria (COUNTIF, SUMIF …) ----

class Criterion
{
public:
    explicit Criterion(const Value &criterion)
    {
        if (!criterion.isText()) {
            m_op = Op::Equal;
            m_value = criterion.isEmpty() ? Value::number(0) : criterion;
            return;
        }
        QString s = criterion.asText();
        static const struct {
            const char16_t *prefix;
            Op op;
        } ops[] = {{u"<=", Op::LessEqual}, {u">=", Op::GreaterEqual}, {u"<>", Op::NotEqual}, {u"<", Op::Less}, {u">", Op::Greater}, {u"=", Op::Equal}};
        for (const auto &o : ops) {
            if (s.startsWith(QStringView(o.prefix))) {
                m_op = o.op;
                s.remove(0, QStringView(o.prefix).size());
                break;
            }
        }
        bool ok = false;
        const double n = s.toDouble(&ok);
        if (ok) {
            m_value = Value::number(n);
        } else if (s.compare(QLatin1String("TRUE"), Qt::CaseInsensitive) == 0 || s.compare(QLatin1String("FALSE"), Qt::CaseInsensitive) == 0) {
            m_value = Value::boolean(s.compare(QLatin1String("TRUE"), Qt::CaseInsensitive) == 0);
        } else {
            m_value = Value::text(s);
            if ((m_op == Op::Equal || m_op == Op::NotEqual) && (s.contains(u'*') || s.contains(u'?'))) {
                m_regex = QRegularExpression(wildcardToRegex(s), QRegularExpression::CaseInsensitiveOption);
                m_useRegex = true;
            }
        }
    }

    bool matches(const Value &v) const
    {
        if (m_useRegex) {
            const bool hit = v.isText() && m_regex.match(v.asText()).hasMatch();
            return m_op == Op::Equal ? hit : !hit;
        }
        if (m_value.isText() && m_value.asText().isEmpty()) {
            const bool empty = v.isEmpty() || (v.isText() && v.asText().isEmpty());
            return m_op == Op::NotEqual ? !empty : empty;
        }
        if (v.isEmpty()) {
            return m_op == Op::NotEqual;
        }
        // Types must agree except for "<>" which matches anything different.
        const bool sameKind = (m_value.isNumber() && v.isNumber()) || (m_value.isText() && v.isText()) || (m_value.isBoolean() && v.isBoolean());
        if (!sameKind) {
            return m_op == Op::NotEqual;
        }
        const int c = Evaluator::compare(v, m_value);
        switch (m_op) {
        case Op::Equal:
            return c == 0;
        case Op::NotEqual:
            return c != 0;
        case Op::Less:
            return c < 0;
        case Op::LessEqual:
            return c <= 0;
        case Op::Greater:
            return c > 0;
        case Op::GreaterEqual:
            return c >= 0;
        }
        return false;
    }

    static QString wildcardToRegex(const QString &pattern)
    {
        QString rx = QStringLiteral("^");
        for (qsizetype i = 0; i < pattern.size(); ++i) {
            const QChar ch = pattern[i];
            if (ch == u'~' && i + 1 < pattern.size()) {
                rx += QRegularExpression::escape(QString(pattern[++i]));
            } else if (ch == u'*') {
                rx += QStringLiteral(".*");
            } else if (ch == u'?') {
                rx += u'.';
            } else {
                rx += QRegularExpression::escape(QString(ch));
            }
        }
        return rx + u'$';
    }

private:
    enum class Op {
        Equal,
        NotEqual,
        Less,
        LessEqual,
        Greater,
        GreaterEqual,
    };
    Op m_op = Op::Equal;
    Value m_value;
    QRegularExpression m_regex;
    bool m_useRegex = false;
};

/**
 * Shared implementation for *IFS functions. Calls @p fn(row, column) for each
 * position (relative to the first criteria range) matching all criteria.
 * Arguments start at @p firstPair and come in (range, criterion) pairs.
 */
Value forEachMatch(FunctionContext &ctx, int firstPair, const std::function<void(int, int)> &fn, int *rowsOut = nullptr, int *colsOut = nullptr)
{
    if ((ctx.count() - firstPair) % 2 != 0 || ctx.count() <= firstPair) {
        return err(Value::Error::Value);
    }
    QList<Matrix> ranges;
    QList<Criterion> criteria;
    for (int i = firstPair; i < ctx.count(); i += 2) {
        const Value c = ctx.scalar(i + 1);
        if (c.isError()) {
            return c;
        }
        ranges.append(ctx.matrix(i));
        criteria.append(Criterion(c));
    }
    const int rows = ranges.first().rows();
    const int cols = ranges.first().columns();
    for (const Matrix &m : std::as_const(ranges)) {
        if (m.rows() != rows || m.columns() != cols) {
            return err(Value::Error::Value);
        }
    }
    for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < cols; ++c) {
            bool all = true;
            for (qsizetype k = 0; k < ranges.size() && all; ++k) {
                all = criteria[k].matches(ranges[k].at(r, c));
            }
            if (all) {
                fn(r, c);
            }
        }
    }
    if (rowsOut) {
        *rowsOut = rows;
    }
    if (colsOut) {
        *colsOut = cols;
    }
    return Value();
}

// ---- Math & Trig ----

Value fnSum(FunctionContext &ctx)
{
    QList<double> numbers;
    const Value e = ctx.collectNumbers(numbers);
    if (!e.isEmpty()) {
        return e;
    }
    return Value::number(std::accumulate(numbers.cbegin(), numbers.cend(), 0.0));
}

Value fnProduct(FunctionContext &ctx)
{
    QList<double> numbers;
    const Value e = ctx.collectNumbers(numbers);
    if (!e.isEmpty()) {
        return e;
    }
    if (numbers.isEmpty()) {
        return Value::number(0);
    }
    return Value::number(std::accumulate(numbers.cbegin(), numbers.cend(), 1.0, std::multiplies<double>()));
}

Value fnSumSq(FunctionContext &ctx)
{
    QList<double> numbers;
    const Value e = ctx.collectNumbers(numbers);
    if (!e.isEmpty()) {
        return e;
    }
    double sum = 0;
    for (double n : std::as_const(numbers)) {
        sum += n * n;
    }
    return Value::number(sum);
}

Value unaryMath(FunctionContext &ctx, double (*f)(double), bool (*domain)(double) = nullptr)
{
    NUM(x, 0);
    if (domain && !domain(x)) {
        return err(Value::Error::Number);
    }
    return Value::number(f(x));
}

Value fnAbs(FunctionContext &ctx)
{
    return unaryMath(ctx, std::fabs);
}
Value fnSqrt(FunctionContext &ctx)
{
    return unaryMath(ctx, std::sqrt, [](double x) {
        return x >= 0;
    });
}
Value fnExp(FunctionContext &ctx)
{
    return unaryMath(ctx, std::exp);
}
Value fnLn(FunctionContext &ctx)
{
    return unaryMath(ctx, std::log, [](double x) {
        return x > 0;
    });
}
Value fnLog10(FunctionContext &ctx)
{
    return unaryMath(ctx, std::log10, [](double x) {
        return x > 0;
    });
}
Value fnSin(FunctionContext &ctx)
{
    return unaryMath(ctx, std::sin);
}
Value fnCos(FunctionContext &ctx)
{
    return unaryMath(ctx, std::cos);
}
Value fnTan(FunctionContext &ctx)
{
    return unaryMath(ctx, std::tan);
}
Value fnAsin(FunctionContext &ctx)
{
    return unaryMath(ctx, std::asin, [](double x) {
        return x >= -1 && x <= 1;
    });
}
Value fnAcos(FunctionContext &ctx)
{
    return unaryMath(ctx, std::acos, [](double x) {
        return x >= -1 && x <= 1;
    });
}
Value fnAtan(FunctionContext &ctx)
{
    return unaryMath(ctx, std::atan);
}
Value fnInt(FunctionContext &ctx)
{
    return unaryMath(ctx, std::floor);
}
Value fnDegrees(FunctionContext &ctx)
{
    NUM(x, 0);
    return Value::number(x * 180.0 / M_PI);
}
Value fnRadians(FunctionContext &ctx)
{
    NUM(x, 0);
    return Value::number(x * M_PI / 180.0);
}
Value fnPi(FunctionContext &)
{
    return Value::number(M_PI);
}

Value fnAtan2(FunctionContext &ctx)
{
    NUM(x, 0);
    NUM(y, 1);
    if (x == 0 && y == 0) {
        return err(Value::Error::DivisionByZero);
    }
    return Value::number(std::atan2(y, x));
}

Value fnLog(FunctionContext &ctx)
{
    NUM(x, 0);
    OPTNUM(base, 1, 10.0);
    if (x <= 0 || base <= 0 || base == 1) {
        return err(Value::Error::Number);
    }
    return Value::number(std::log(x) / std::log(base));
}

Value fnPower(FunctionContext &ctx)
{
    NUM(x, 0);
    NUM(y, 1);
    if (x == 0 && y == 0) {
        return err(Value::Error::Number);
    }
    if (x == 0 && y < 0) {
        return err(Value::Error::DivisionByZero);
    }
    return Value::number(std::pow(x, y));
}

Value fnSign(FunctionContext &ctx)
{
    NUM(x, 0);
    return Value::number(x > 0 ? 1 : (x < 0 ? -1 : 0));
}

double roundHalfAway(double x, int digits)
{
    const double factor = std::pow(10.0, digits);
    // Compensate for binary representation (e.g. 2.675 → 2.68 like Microsoft Excel).
    const double scaled = x * factor;
    const double rounded = std::round(scaled + (scaled >= 0 ? 1e-9 : -1e-9));
    return rounded / factor;
}

Value fnRound(FunctionContext &ctx)
{
    NUM(x, 0);
    OPTNUM(d, 1, 0);
    return Value::number(roundHalfAway(x, int(std::trunc(d))));
}

Value fnRoundUp(FunctionContext &ctx)
{
    NUM(x, 0);
    OPTNUM(d, 1, 0);
    const double f = std::pow(10.0, std::trunc(d));
    const double scaled = x * f;
    const double r = std::fabs(scaled - std::round(scaled)) < 1e-9 ? std::round(scaled) : (x >= 0 ? std::ceil(scaled) : std::floor(scaled));
    return Value::number(r / f);
}

Value fnRoundDown(FunctionContext &ctx)
{
    NUM(x, 0);
    OPTNUM(d, 1, 0);
    const double f = std::pow(10.0, std::trunc(d));
    const double scaled = x * f;
    const double r = std::fabs(scaled - std::round(scaled)) < 1e-9 ? std::round(scaled) : std::trunc(scaled);
    return Value::number(r / f);
}

Value fnTrunc(FunctionContext &ctx)
{
    return fnRoundDown(ctx);
}

Value fnMod(FunctionContext &ctx)
{
    NUM(n, 0);
    NUM(d, 1);
    if (d == 0) {
        return err(Value::Error::DivisionByZero);
    }
    return Value::number(n - d * std::floor(n / d));
}

Value fnQuotient(FunctionContext &ctx)
{
    NUM(n, 0);
    NUM(d, 1);
    if (d == 0) {
        return err(Value::Error::DivisionByZero);
    }
    return Value::number(std::trunc(n / d));
}

Value fnCeiling(FunctionContext &ctx)
{
    NUM(x, 0);
    OPTNUM(sig, 1, x >= 0 ? 1.0 : -1.0);
    if (sig == 0) {
        return Value::number(0);
    }
    if (x > 0 && sig < 0) {
        return err(Value::Error::Number);
    }
    return Value::number(std::ceil(x / sig - 1e-12) * sig);
}

Value fnFloor(FunctionContext &ctx)
{
    NUM(x, 0);
    OPTNUM(sig, 1, x >= 0 ? 1.0 : -1.0);
    if (sig == 0) {
        return err(Value::Error::DivisionByZero);
    }
    if (x > 0 && sig < 0) {
        return err(Value::Error::Number);
    }
    return Value::number(std::floor(x / sig + 1e-12) * sig);
}

Value fnCeilingMath(FunctionContext &ctx)
{
    NUM(x, 0);
    OPTNUM(sig, 1, 1.0);
    OPTNUM(mode, 2, 0);
    sig = std::fabs(sig);
    if (sig == 0) {
        return Value::number(0);
    }
    if (x < 0 && mode != 0) {
        return Value::number(-std::ceil(-x / sig - 1e-12) * sig);
    }
    return Value::number(std::ceil(x / sig - 1e-12) * sig);
}

Value fnFloorMath(FunctionContext &ctx)
{
    NUM(x, 0);
    OPTNUM(sig, 1, 1.0);
    OPTNUM(mode, 2, 0);
    sig = std::fabs(sig);
    if (sig == 0) {
        return Value::number(0);
    }
    if (x < 0 && mode != 0) {
        return Value::number(-std::floor(-x / sig + 1e-12) * sig);
    }
    return Value::number(std::floor(x / sig + 1e-12) * sig);
}

Value fnMRound(FunctionContext &ctx)
{
    NUM(x, 0);
    NUM(m, 1);
    if (m == 0) {
        return Value::number(0);
    }
    if ((x > 0 && m < 0) || (x < 0 && m > 0)) {
        return err(Value::Error::Number);
    }
    return Value::number(roundHalfAway(x / m, 0) * m);
}

Value fnEven(FunctionContext &ctx)
{
    NUM(x, 0);
    const double r = std::ceil(std::fabs(x) / 2.0) * 2.0;
    return Value::number(x < 0 ? -r : r);
}

Value fnOdd(FunctionContext &ctx)
{
    NUM(x, 0);
    double r = std::ceil(std::fabs(x));
    if (std::fmod(r, 2.0) == 0.0) {
        r += 1;
    }
    return Value::number(x < 0 ? -r : r);
}

Value fnFact(FunctionContext &ctx)
{
    NUM(x, 0);
    if (x < 0) {
        return err(Value::Error::Number);
    }
    double r = 1;
    for (int i = 2; i <= int(x); ++i) {
        r *= i;
    }
    return Value::number(r);
}

Value fnCombin(FunctionContext &ctx)
{
    NUM(n, 0);
    NUM(k, 1);
    n = std::trunc(n);
    k = std::trunc(k);
    if (n < 0 || k < 0 || k > n) {
        return err(Value::Error::Number);
    }
    double r = 1;
    for (int i = 1; i <= int(k); ++i) {
        r = r * (n - k + i) / i;
    }
    return Value::number(std::round(r));
}

Value fnGcd(FunctionContext &ctx)
{
    QList<double> numbers;
    const Value e = ctx.collectNumbers(numbers);
    if (!e.isEmpty()) {
        return e;
    }
    long long g = 0;
    for (double n : std::as_const(numbers)) {
        if (n < 0) {
            return err(Value::Error::Number);
        }
        g = std::gcd(g, static_cast<long long>(n));
    }
    return Value::number(double(g));
}

Value fnLcm(FunctionContext &ctx)
{
    QList<double> numbers;
    const Value e = ctx.collectNumbers(numbers);
    if (!e.isEmpty()) {
        return e;
    }
    long long l = 1;
    for (double n : std::as_const(numbers)) {
        if (n < 0) {
            return err(Value::Error::Number);
        }
        if (n == 0) {
            return Value::number(0);
        }
        l = std::lcm(l, static_cast<long long>(n));
    }
    return Value::number(double(l));
}

Value fnRand(FunctionContext &)
{
    return Value::number(QRandomGenerator::global()->generateDouble());
}

Value fnRandBetween(FunctionContext &ctx)
{
    NUM(lo, 0);
    NUM(hi, 1);
    const qint64 a = qint64(std::ceil(lo));
    const qint64 b = qint64(std::floor(hi));
    if (a > b) {
        return err(Value::Error::Number);
    }
    return Value::number(double(QRandomGenerator::global()->bounded(a, b + 1)));
}

Value fnSumProduct(FunctionContext &ctx)
{
    QList<Matrix> arrays;
    for (int i = 0; i < ctx.count(); ++i) {
        arrays.append(ctx.matrix(i));
    }
    const int rows = arrays.first().rows();
    const int cols = arrays.first().columns();
    for (const Matrix &m : std::as_const(arrays)) {
        if (m.rows() != rows || m.columns() != cols) {
            return err(Value::Error::Value);
        }
    }
    double sum = 0;
    for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < cols; ++c) {
            double product = 1;
            for (const Matrix &m : std::as_const(arrays)) {
                const Value v = m.at(r, c);
                if (v.isError()) {
                    return v;
                }
                product *= v.isNumber() ? v.asNumber() : 0.0;
            }
            sum += product;
        }
    }
    return Value::number(sum);
}

Value fnSumIf(FunctionContext &ctx)
{
    const Value c = ctx.scalar(1);
    if (c.isError()) {
        return c;
    }
    const Criterion criterion(c);
    const Matrix range = ctx.matrix(0);
    const Matrix sumRange = ctx.isMissing(2) ? range : ctx.matrix(2);
    double sum = 0;
    for (int r = 0; r < range.rows(); ++r) {
        for (int col = 0; col < range.columns(); ++col) {
            if (criterion.matches(range.at(r, col))) {
                const Value v = sumRange.at(r, col);
                if (v.isError()) {
                    return v;
                }
                if (v.isNumber()) {
                    sum += v.asNumber();
                }
            }
        }
    }
    return Value::number(sum);
}

Value fnSumIfs(FunctionContext &ctx)
{
    const Matrix sumRange = ctx.matrix(0);
    double sum = 0;
    Value error;
    const Value e = forEachMatch(ctx, 1, [&](int r, int c) {
        const Value v = sumRange.at(r, c);
        if (v.isError()) {
            error = v;
        } else if (v.isNumber()) {
            sum += v.asNumber();
        }
    });
    if (!e.isEmpty()) {
        return e;
    }
    return error.isEmpty() ? Value::number(sum) : error;
}

// ---- Statistical ----

Value fnAverage(FunctionContext &ctx)
{
    QList<double> numbers;
    const Value e = ctx.collectNumbers(numbers);
    if (!e.isEmpty()) {
        return e;
    }
    if (numbers.isEmpty()) {
        return err(Value::Error::DivisionByZero);
    }
    return Value::number(std::accumulate(numbers.cbegin(), numbers.cend(), 0.0) / numbers.size());
}

Value fnAverageA(FunctionContext &ctx)
{
    QList<double> numbers;
    const Value e = ctx.collectNumbers(numbers, true);
    if (!e.isEmpty()) {
        return e;
    }
    if (numbers.isEmpty()) {
        return err(Value::Error::DivisionByZero);
    }
    return Value::number(std::accumulate(numbers.cbegin(), numbers.cend(), 0.0) / numbers.size());
}

Value fnAverageIf(FunctionContext &ctx)
{
    const Value c = ctx.scalar(1);
    if (c.isError()) {
        return c;
    }
    const Criterion criterion(c);
    const Matrix range = ctx.matrix(0);
    const Matrix avgRange = ctx.isMissing(2) ? range : ctx.matrix(2);
    double sum = 0;
    int n = 0;
    for (int r = 0; r < range.rows(); ++r) {
        for (int col = 0; col < range.columns(); ++col) {
            if (criterion.matches(range.at(r, col))) {
                const Value v = avgRange.at(r, col);
                if (v.isNumber()) {
                    sum += v.asNumber();
                    ++n;
                }
            }
        }
    }
    return n ? Value::number(sum / n) : err(Value::Error::DivisionByZero);
}

Value fnAverageIfs(FunctionContext &ctx)
{
    const Matrix avgRange = ctx.matrix(0);
    double sum = 0;
    int n = 0;
    const Value e = forEachMatch(ctx, 1, [&](int r, int c) {
        const Value v = avgRange.at(r, c);
        if (v.isNumber()) {
            sum += v.asNumber();
            ++n;
        }
    });
    if (!e.isEmpty()) {
        return e;
    }
    return n ? Value::number(sum / n) : err(Value::Error::DivisionByZero);
}

Value fnCount(FunctionContext &ctx)
{
    int n = 0;
    for (int i = 0; i < ctx.count(); ++i) {
        if (ctx.isMissing(i)) {
            continue;
        }
        ctx.forEachValue(i, [&](const Value &v, bool direct) {
            if (v.isNumber()) {
                ++n;
            } else if (direct && v.isBoolean()) {
                ++n;
            } else if (direct && v.isText()) {
                bool ok = false;
                v.toNumber(&ok);
                if (ok) {
                    ++n;
                }
            }
            return true;
        });
    }
    return Value::number(n);
}

Value fnCountA(FunctionContext &ctx)
{
    int n = 0;
    for (int i = 0; i < ctx.count(); ++i) {
        if (ctx.isMissing(i)) {
            continue;
        }
        ctx.forEachValue(i, [&](const Value &v, bool) {
            if (!v.isEmpty()) {
                ++n;
            }
            return true;
        });
    }
    return Value::number(n);
}

Value fnCountBlank(FunctionContext &ctx)
{
    const Matrix m = ctx.matrix(0);
    const Operand &op = ctx.operand(0);
    qint64 total = op.kind == Operand::Kind::Reference ? qint64(op.range.rowCount()) * op.range.columnCount() : qint64(m.rows()) * m.columns();
    qint64 filled = 0;
    ctx.forEachValue(0, [&](const Value &v, bool) {
        if (!v.isEmpty() && !(v.isText() && v.asText().isEmpty())) {
            ++filled;
        }
        return true;
    });
    return Value::number(double(total - filled));
}

Value fnCountIf(FunctionContext &ctx)
{
    const Value c = ctx.scalar(1);
    if (c.isError()) {
        return c;
    }
    const Criterion criterion(c);
    const Matrix range = ctx.matrix(0);
    int n = 0;
    for (int r = 0; r < range.rows(); ++r) {
        for (int col = 0; col < range.columns(); ++col) {
            if (criterion.matches(range.at(r, col))) {
                ++n;
            }
        }
    }
    return Value::number(n);
}

Value fnCountIfs(FunctionContext &ctx)
{
    int n = 0;
    const Value e = forEachMatch(ctx, 0, [&](int, int) {
        ++n;
    });
    return e.isEmpty() ? Value::number(n) : e;
}

Value minMax(FunctionContext &ctx, bool max)
{
    QList<double> numbers;
    const Value e = ctx.collectNumbers(numbers);
    if (!e.isEmpty()) {
        return e;
    }
    if (numbers.isEmpty()) {
        return Value::number(0);
    }
    return Value::number(max ? *std::max_element(numbers.cbegin(), numbers.cend()) : *std::min_element(numbers.cbegin(), numbers.cend()));
}

Value fnMax(FunctionContext &ctx)
{
    return minMax(ctx, true);
}
Value fnMin(FunctionContext &ctx)
{
    return minMax(ctx, false);
}

Value minMaxIfs(FunctionContext &ctx, bool max)
{
    const Matrix range = ctx.matrix(0);
    bool any = false;
    double best = 0;
    const Value e = forEachMatch(ctx, 1, [&](int r, int c) {
        const Value v = range.at(r, c);
        if (v.isNumber()) {
            if (!any || (max ? v.asNumber() > best : v.asNumber() < best)) {
                best = v.asNumber();
            }
            any = true;
        }
    });
    if (!e.isEmpty()) {
        return e;
    }
    return Value::number(any ? best : 0);
}

Value fnMaxIfs(FunctionContext &ctx)
{
    return minMaxIfs(ctx, true);
}
Value fnMinIfs(FunctionContext &ctx)
{
    return minMaxIfs(ctx, false);
}

Value fnMedian(FunctionContext &ctx)
{
    QList<double> numbers;
    const Value e = ctx.collectNumbers(numbers);
    if (!e.isEmpty()) {
        return e;
    }
    if (numbers.isEmpty()) {
        return err(Value::Error::Number);
    }
    std::sort(numbers.begin(), numbers.end());
    const qsizetype n = numbers.size();
    return Value::number(n % 2 ? numbers[n / 2] : (numbers[n / 2 - 1] + numbers[n / 2]) / 2.0);
}

Value fnMode(FunctionContext &ctx)
{
    QList<double> numbers;
    const Value e = ctx.collectNumbers(numbers);
    if (!e.isEmpty()) {
        return e;
    }
    QHash<double, int> counts;
    double best = 0;
    int bestCount = 1;
    for (double n : std::as_const(numbers)) {
        const int c = ++counts[n];
        if (c > bestCount) {
            bestCount = c;
            best = n;
        }
    }
    return bestCount > 1 ? Value::number(best) : err(Value::Error::NotAvailable);
}

Value variance(FunctionContext &ctx, bool sample, bool stddev)
{
    QList<double> numbers;
    const Value e = ctx.collectNumbers(numbers);
    if (!e.isEmpty()) {
        return e;
    }
    const qsizetype n = numbers.size();
    if (n < (sample ? 2 : 1)) {
        return err(Value::Error::DivisionByZero);
    }
    const double mean = std::accumulate(numbers.cbegin(), numbers.cend(), 0.0) / n;
    double sq = 0;
    for (double x : std::as_const(numbers)) {
        sq += (x - mean) * (x - mean);
    }
    const double var = sq / (sample ? n - 1 : n);
    return Value::number(stddev ? std::sqrt(var) : var);
}

Value fnStdevS(FunctionContext &ctx)
{
    return variance(ctx, true, true);
}
Value fnStdevP(FunctionContext &ctx)
{
    return variance(ctx, false, true);
}
Value fnVarS(FunctionContext &ctx)
{
    return variance(ctx, true, false);
}
Value fnVarP(FunctionContext &ctx)
{
    return variance(ctx, false, false);
}

Value largeSmall(FunctionContext &ctx, bool large)
{
    QList<double> numbers;
    ctx.forEachValue(0, [&](const Value &v, bool) {
        if (v.isNumber()) {
            numbers.append(v.asNumber());
        }
        return true;
    });
    NUM(k, 1);
    const int idx = int(std::ceil(k)) - 1;
    if (idx < 0 || idx >= numbers.size()) {
        return err(Value::Error::Number);
    }
    std::sort(numbers.begin(), numbers.end());
    if (large) {
        std::reverse(numbers.begin(), numbers.end());
    }
    return Value::number(numbers[idx]);
}

Value fnLarge(FunctionContext &ctx)
{
    return largeSmall(ctx, true);
}
Value fnSmall(FunctionContext &ctx)
{
    return largeSmall(ctx, false);
}

Value fnRank(FunctionContext &ctx)
{
    NUM(x, 0);
    OPTNUM(order, 2, 0);
    int rank = 1;
    bool found = false;
    ctx.forEachValue(1, [&](const Value &v, bool) {
        if (v.isNumber()) {
            if (v.asNumber() == x) {
                found = true;
            } else if (order == 0 ? v.asNumber() > x : v.asNumber() < x) {
                ++rank;
            }
        }
        return true;
    });
    return found ? Value::number(rank) : err(Value::Error::NotAvailable);
}

// ---- Logical ----

Value fnIf(FunctionContext &ctx)
{
    const Value cond = ctx.scalar(0);
    if (cond.isError()) {
        return cond;
    }
    bool ok = false;
    const bool b = cond.toBoolean(&ok);
    if (!ok) {
        return err(Value::Error::Value);
    }
    if (b) {
        return ctx.isMissing(1) ? (ctx.count() > 1 ? Value::number(0) : Value::boolean(true)) : ctx.scalar(1);
    }
    if (ctx.count() < 3) {
        return Value::boolean(false);
    }
    return ctx.isMissing(2) ? Value::number(0) : ctx.scalar(2);
}

Value fnIfs(FunctionContext &ctx)
{
    if (ctx.count() % 2 != 0) {
        return err(Value::Error::Value);
    }
    for (int i = 0; i < ctx.count(); i += 2) {
        bool b = false;
        Value e;
        if (!boolean(ctx, i, b, e)) {
            return e;
        }
        if (b) {
            return ctx.scalar(i + 1);
        }
    }
    return err(Value::Error::NotAvailable);
}

Value fnIfError(FunctionContext &ctx)
{
    const Value v = ctx.scalar(0);
    return v.isError() ? ctx.scalar(1) : v;
}

Value fnIfNa(FunctionContext &ctx)
{
    const Value v = ctx.scalar(0);
    return v.isError() && v.asError() == Value::Error::NotAvailable ? ctx.scalar(1) : v;
}

Value logicalFold(FunctionContext &ctx, int mode) // 0 AND, 1 OR, 2 XOR
{
    bool any = false;
    bool result = mode == 0;
    Value error;
    for (int i = 0; i < ctx.count() && error.isEmpty(); ++i) {
        ctx.forEachValue(i, [&](const Value &v, bool direct) {
            if (v.isError()) {
                error = v;
                return false;
            }
            if (v.isEmpty() || (v.isText() && !direct)) {
                return true;
            }
            bool ok = false;
            const bool b = v.toBoolean(&ok);
            if (!ok) {
                error = err(Value::Error::Value);
                return false;
            }
            any = true;
            if (mode == 0) {
                result = result && b;
            } else if (mode == 1) {
                result = result || b;
            } else {
                result = result != b;
            }
            return true;
        });
    }
    if (!error.isEmpty()) {
        return error;
    }
    return any ? Value::boolean(result) : err(Value::Error::Value);
}

Value fnAnd(FunctionContext &ctx)
{
    return logicalFold(ctx, 0);
}
Value fnOr(FunctionContext &ctx)
{
    return logicalFold(ctx, 1);
}
Value fnXor(FunctionContext &ctx)
{
    return logicalFold(ctx, 2);
}

Value fnNot(FunctionContext &ctx)
{
    bool b = false;
    Value e;
    if (!boolean(ctx, 0, b, e)) {
        return e;
    }
    return Value::boolean(!b);
}

Value fnTrue(FunctionContext &)
{
    return Value::boolean(true);
}
Value fnFalse(FunctionContext &)
{
    return Value::boolean(false);
}

Value fnSwitch(FunctionContext &ctx)
{
    const Value expr = ctx.scalar(0);
    if (expr.isError()) {
        return expr;
    }
    int i = 1;
    for (; i + 1 < ctx.count(); i += 2) {
        if (Evaluator::compare(expr, ctx.scalar(i)) == 0) {
            return ctx.scalar(i + 1);
        }
    }
    return i < ctx.count() ? ctx.scalar(i) : err(Value::Error::NotAvailable);
}

// ---- Information ----

Value fnIsBlank(FunctionContext &ctx)
{
    return Value::boolean(ctx.scalar(0).isEmpty());
}
Value fnIsNumber(FunctionContext &ctx)
{
    return Value::boolean(ctx.scalar(0).isNumber());
}
Value fnIsText(FunctionContext &ctx)
{
    return Value::boolean(ctx.scalar(0).isText());
}
Value fnIsNonText(FunctionContext &ctx)
{
    return Value::boolean(!ctx.scalar(0).isText());
}
Value fnIsLogical(FunctionContext &ctx)
{
    return Value::boolean(ctx.scalar(0).isBoolean());
}
Value fnIsError(FunctionContext &ctx)
{
    return Value::boolean(ctx.scalar(0).isError());
}
Value fnIsErr(FunctionContext &ctx)
{
    const Value v = ctx.scalar(0);
    return Value::boolean(v.isError() && v.asError() != Value::Error::NotAvailable);
}
Value fnIsNa(FunctionContext &ctx)
{
    const Value v = ctx.scalar(0);
    return Value::boolean(v.isError() && v.asError() == Value::Error::NotAvailable);
}
Value fnIsEven(FunctionContext &ctx)
{
    NUM(x, 0);
    return Value::boolean(std::fmod(std::trunc(std::fabs(x)), 2.0) == 0.0);
}
Value fnIsOdd(FunctionContext &ctx)
{
    NUM(x, 0);
    return Value::boolean(std::fmod(std::trunc(std::fabs(x)), 2.0) != 0.0);
}
Value fnNa(FunctionContext &)
{
    return err(Value::Error::NotAvailable);
}

Value fnN(FunctionContext &ctx)
{
    const Value v = ctx.scalar(0);
    if (v.isError()) {
        return v;
    }
    return Value::number(v.isNumber() || v.isBoolean() ? v.asNumber() : 0);
}

Value fnRow(FunctionContext &ctx)
{
    if (ctx.isMissing(0)) {
        return Value::number(ctx.position().row + 1);
    }
    const Operand &op = ctx.operand(0);
    if (op.kind != Operand::Kind::Reference) {
        return err(Value::Error::Value);
    }
    return Value::number(op.range.top + 1);
}

Value fnColumn(FunctionContext &ctx)
{
    if (ctx.isMissing(0)) {
        return Value::number(ctx.position().column + 1);
    }
    const Operand &op = ctx.operand(0);
    if (op.kind != Operand::Kind::Reference) {
        return err(Value::Error::Value);
    }
    return Value::number(op.range.left + 1);
}

Value fnRows(FunctionContext &ctx)
{
    const Operand &op = ctx.operand(0);
    if (op.kind == Operand::Kind::Reference) {
        return Value::number(op.range.rowCount());
    }
    return Value::number(ctx.matrix(0).rows());
}

Value fnColumns(FunctionContext &ctx)
{
    const Operand &op = ctx.operand(0);
    if (op.kind == Operand::Kind::Reference) {
        return Value::number(op.range.columnCount());
    }
    return Value::number(ctx.matrix(0).columns());
}

// ---- Lookup & Reference ----

/// Finds @p needle in a vector; mode 0 exact, 1 = largest ≤ (sorted asc), -1 = smallest ≥ (sorted desc).
int lookupIndex(const Value &needle, int count, const std::function<Value(int)> &at, int mode)
{
    if (mode == 0) {
        const bool wildcard = needle.isText() && (needle.asText().contains(u'*') || needle.asText().contains(u'?'));
        QRegularExpression rx;
        if (wildcard) {
            rx = QRegularExpression(Criterion::wildcardToRegex(needle.asText()), QRegularExpression::CaseInsensitiveOption);
        }
        for (int i = 0; i < count; ++i) {
            const Value v = at(i);
            if (wildcard) {
                if (v.isText() && rx.match(v.asText()).hasMatch()) {
                    return i;
                }
            } else if (!v.isEmpty() && v.type() == needle.type() && Evaluator::compare(v, needle) == 0) {
                return i;
            }
        }
        return -1;
    }
    // Approximate match: binary search like Microsoft Excel.
    int lo = 0;
    int hi = count - 1;
    int result = -1;
    while (lo <= hi) {
        const int mid = (lo + hi) / 2;
        const Value v = at(mid);
        const int c = v.isEmpty() ? 1 : Evaluator::compare(v, needle);
        if (mode > 0 ? c <= 0 : c >= 0) {
            if (v.type() == needle.type()) {
                result = mid;
            }
            lo = mid + 1;
        } else {
            hi = mid - 1;
        }
    }
    return result;
}

Value fnVLookup(FunctionContext &ctx)
{
    const Value needle = ctx.scalar(0);
    if (needle.isError()) {
        return needle;
    }
    const Matrix table = ctx.matrix(1);
    NUM(colIndex, 2);
    bool approximate = true;
    if (!ctx.isMissing(3)) {
        Value e;
        if (!boolean(ctx, 3, approximate, e)) {
            return e;
        }
    }
    const int col = int(colIndex) - 1;
    if (col < 0) {
        return err(Value::Error::Value);
    }
    if (col >= table.columns()) {
        return err(Value::Error::Reference);
    }
    const int row = lookupIndex(
        needle,
        table.rows(),
        [&](int i) {
            return table.at(i, 0);
        },
        approximate ? 1 : 0);
    return row < 0 ? err(Value::Error::NotAvailable) : table.at(row, col);
}

Value fnHLookup(FunctionContext &ctx)
{
    const Value needle = ctx.scalar(0);
    if (needle.isError()) {
        return needle;
    }
    const Matrix table = ctx.matrix(1);
    NUM(rowIndex, 2);
    bool approximate = true;
    if (!ctx.isMissing(3)) {
        Value e;
        if (!boolean(ctx, 3, approximate, e)) {
            return e;
        }
    }
    const int row = int(rowIndex) - 1;
    if (row < 0) {
        return err(Value::Error::Value);
    }
    if (row >= table.rows()) {
        return err(Value::Error::Reference);
    }
    const int col = lookupIndex(
        needle,
        table.columns(),
        [&](int i) {
            return table.at(0, i);
        },
        approximate ? 1 : 0);
    return col < 0 ? err(Value::Error::NotAvailable) : table.at(row, col);
}

Value fnMatch(FunctionContext &ctx)
{
    const Value needle = ctx.scalar(0);
    if (needle.isError()) {
        return needle;
    }
    const Matrix m = ctx.matrix(1);
    OPTNUM(type, 2, 1);
    if (m.rows() != 1 && m.columns() != 1) {
        return err(Value::Error::NotAvailable);
    }
    const bool vertical = m.columns() == 1;
    const int count = vertical ? m.rows() : m.columns();
    const int mode = type > 0 ? 1 : (type < 0 ? -1 : 0);
    const int idx = lookupIndex(
        needle,
        count,
        [&](int i) {
            return vertical ? m.at(i, 0) : m.at(0, i);
        },
        mode);
    return idx < 0 ? err(Value::Error::NotAvailable) : Value::number(idx + 1);
}

Value fnXLookup(FunctionContext &ctx)
{
    const Value needle = ctx.scalar(0);
    if (needle.isError()) {
        return needle;
    }
    const Matrix lookup = ctx.matrix(1);
    const Matrix result = ctx.matrix(2);
    OPTNUM(matchMode, 4, 0);
    const bool vertical = lookup.columns() == 1;
    const int count = vertical ? lookup.rows() : lookup.columns();
    auto at = [&](int i) {
        return vertical ? lookup.at(i, 0) : lookup.at(0, i);
    };
    int idx = lookupIndex(needle, count, at, 0);
    if (idx < 0 && (matchMode == -1 || matchMode == 1)) {
        // Next smaller / larger item (unsorted scan).
        for (int i = 0; i < count; ++i) {
            const Value v = at(i);
            if (v.isEmpty() || v.type() != needle.type()) {
                continue;
            }
            const int c = Evaluator::compare(v, needle);
            if ((matchMode == -1 && c < 0 && (idx < 0 || Evaluator::compare(v, at(idx)) > 0))
                || (matchMode == 1 && c > 0 && (idx < 0 || Evaluator::compare(v, at(idx)) < 0))) {
                idx = i;
            }
        }
    }
    if (idx < 0) {
        return ctx.isMissing(3) ? err(Value::Error::NotAvailable) : ctx.scalar(3);
    }
    return vertical ? result.at(idx, 0) : result.at(0, idx);
}

Value fnIndex(FunctionContext &ctx)
{
    const Matrix m = ctx.matrix(0);
    OPTNUM(rowArg, 1, 0);
    OPTNUM(colArg, 2, 0);
    int row = int(rowArg);
    int col = int(colArg);
    if (m.rows() == 1 && ctx.count() == 2) {
        col = row;
        row = 1;
    }
    if (row == 0) {
        row = 1;
    }
    if (col == 0) {
        col = 1;
    }
    if (row < 1 || col < 1 || row > m.rows() || col > m.columns()) {
        return err(Value::Error::Reference);
    }
    return m.at(row - 1, col - 1);
}

Value fnChoose(FunctionContext &ctx)
{
    NUM(index, 0);
    const int i = int(index);
    if (i < 1 || i >= ctx.count()) {
        return err(Value::Error::Value);
    }
    return ctx.scalar(i);
}

// ---- Text ----

Value fnLen(FunctionContext &ctx)
{
    TEXT(s, 0);
    return Value::number(double(s.size()));
}

Value fnLeft(FunctionContext &ctx)
{
    TEXT(s, 0);
    OPTNUM(n, 1, 1);
    if (n < 0) {
        return err(Value::Error::Value);
    }
    return Value::text(s.left(qsizetype(n)));
}

Value fnRight(FunctionContext &ctx)
{
    TEXT(s, 0);
    OPTNUM(n, 1, 1);
    if (n < 0) {
        return err(Value::Error::Value);
    }
    return Value::text(s.right(qsizetype(n)));
}

Value fnMid(FunctionContext &ctx)
{
    TEXT(s, 0);
    NUM(start, 1);
    NUM(n, 2);
    if (start < 1 || n < 0) {
        return err(Value::Error::Value);
    }
    return Value::text(s.mid(qsizetype(start) - 1, qsizetype(n)));
}

Value fnUpper(FunctionContext &ctx)
{
    TEXT(s, 0);
    return Value::text(s.toUpper());
}

Value fnLower(FunctionContext &ctx)
{
    TEXT(s, 0);
    return Value::text(s.toLower());
}

Value fnProper(FunctionContext &ctx)
{
    TEXT(s, 0);
    bool start = true;
    for (QChar &ch : s) {
        if (ch.isLetter()) {
            ch = start ? ch.toUpper() : ch.toLower();
            start = false;
        } else {
            start = true;
        }
    }
    return Value::text(s);
}

Value fnTrim(FunctionContext &ctx)
{
    TEXT(s, 0);
    return Value::text(s.simplified());
}

Value fnClean(FunctionContext &ctx)
{
    TEXT(s, 0);
    s.removeIf([](QChar ch) {
        return ch.unicode() < 32;
    });
    return Value::text(s);
}

Value fnConcat(FunctionContext &ctx)
{
    QString result;
    Value error;
    for (int i = 0; i < ctx.count() && error.isEmpty(); ++i) {
        ctx.forEachValue(i, [&](const Value &v, bool) {
            if (v.isError()) {
                error = v;
                return false;
            }
            result += v.toText();
            return true;
        });
    }
    return error.isEmpty() ? Value::text(result) : error;
}

Value fnConcatenate(FunctionContext &ctx)
{
    QString result;
    for (int i = 0; i < ctx.count(); ++i) {
        const Value v = ctx.scalar(i);
        if (v.isError()) {
            return v;
        }
        result += v.toText();
    }
    return Value::text(result);
}

Value fnTextJoin(FunctionContext &ctx)
{
    TEXT(delimiter, 0);
    bool ignoreEmpty = true;
    {
        Value e;
        if (!boolean(ctx, 1, ignoreEmpty, e)) {
            return e;
        }
    }
    QStringList parts;
    Value error;
    for (int i = 2; i < ctx.count() && error.isEmpty(); ++i) {
        ctx.forEachValue(i, [&](const Value &v, bool) {
            if (v.isError()) {
                error = v;
                return false;
            }
            const QString s = v.toText();
            if (!(ignoreEmpty && s.isEmpty())) {
                parts.append(s);
            }
            return true;
        });
    }
    return error.isEmpty() ? Value::text(parts.join(delimiter)) : error;
}

Value fnSubstitute(FunctionContext &ctx)
{
    TEXT(s, 0);
    TEXT(oldText, 1);
    TEXT(newText, 2);
    if (oldText.isEmpty()) {
        return Value::text(s);
    }
    if (ctx.isMissing(3)) {
        return Value::text(s.replace(oldText, newText));
    }
    NUM(instance, 3);
    if (instance < 1) {
        return err(Value::Error::Value);
    }
    qsizetype pos = -1;
    for (int i = 0; i < int(instance); ++i) {
        pos = s.indexOf(oldText, pos + 1);
        if (pos < 0) {
            return Value::text(s);
        }
    }
    return Value::text(s.replace(pos, oldText.size(), newText));
}

Value fnReplace(FunctionContext &ctx)
{
    TEXT(s, 0);
    NUM(start, 1);
    NUM(n, 2);
    TEXT(newText, 3);
    if (start < 1 || n < 0) {
        return err(Value::Error::Value);
    }
    return Value::text(s.replace(qsizetype(start) - 1, qsizetype(n), newText));
}

Value findImpl(FunctionContext &ctx, bool caseSensitive)
{
    TEXT(needle, 0);
    TEXT(haystack, 1);
    OPTNUM(start, 2, 1);
    if (start < 1 || start > haystack.size() + 1) {
        return err(Value::Error::Value);
    }
    qsizetype pos;
    if (caseSensitive) {
        pos = haystack.indexOf(needle, qsizetype(start) - 1);
    } else {
        const QRegularExpression rx(Criterion::wildcardToRegex(needle).mid(1).chopped(1), QRegularExpression::CaseInsensitiveOption);
        pos = haystack.indexOf(rx, qsizetype(start) - 1);
    }
    return pos < 0 ? err(Value::Error::Value) : Value::number(double(pos + 1));
}

Value fnFind(FunctionContext &ctx)
{
    return findImpl(ctx, true);
}
Value fnSearch(FunctionContext &ctx)
{
    return findImpl(ctx, false);
}

Value fnRept(FunctionContext &ctx)
{
    TEXT(s, 0);
    NUM(n, 1);
    if (n < 0 || s.size() * n > 32767) {
        return err(Value::Error::Value);
    }
    return Value::text(s.repeated(qsizetype(n)));
}

Value fnExact(FunctionContext &ctx)
{
    TEXT(a, 0);
    TEXT(b, 1);
    return Value::boolean(a == b);
}

Value fnValue(FunctionContext &ctx)
{
    const Value v = ctx.scalar(0);
    if (v.isError() || v.isNumber()) {
        return v;
    }
    bool ok = false;
    const double n = v.toNumber(&ok);
    return ok ? Value::number(n) : err(Value::Error::Value);
}

Value fnT(FunctionContext &ctx)
{
    const Value v = ctx.scalar(0);
    if (v.isError()) {
        return v;
    }
    return Value::text(v.isText() ? v.asText() : QString());
}

Value fnText(FunctionContext &ctx)
{
    const Value v = ctx.scalar(0);
    if (v.isError()) {
        return v;
    }
    TEXT(format, 1);
    return Value::text(NumberFormat::format(v, format, QLocale(), ctx.workbook()->date1904()).text);
}

Value fnChar(FunctionContext &ctx)
{
    NUM(n, 0);
    if (n < 1 || n > 255) {
        return err(Value::Error::Value);
    }
    return Value::text(QString(QChar(int(n))));
}

Value fnCode(FunctionContext &ctx)
{
    TEXT(s, 0);
    if (s.isEmpty()) {
        return err(Value::Error::Value);
    }
    return Value::number(s.front().unicode());
}

// ---- Date & Time ----

double nowSerial(bool date1904)
{
    const QDateTime now = QDateTime::currentDateTime();
    return dateToSerial(now.date(), date1904) + now.time().msecsSinceStartOfDay() / 86400000.0;
}

Value fnToday(FunctionContext &ctx)
{
    return Value::number(dateToSerial(QDate::currentDate(), ctx.workbook()->date1904()));
}

Value fnNow(FunctionContext &ctx)
{
    return Value::number(nowSerial(ctx.workbook()->date1904()));
}

Value fnDate(FunctionContext &ctx)
{
    NUM(y, 0);
    NUM(m, 1);
    NUM(d, 2);
    int year = int(y);
    if (year < 1900) {
        year += 1900;
    }
    const QDate base = QDate(year, 1, 1).addMonths(int(m) - 1).addDays(qint64(d) - 1);
    if (!base.isValid()) {
        return err(Value::Error::Number);
    }
    return Value::number(dateToSerial(base, ctx.workbook()->date1904()));
}

Value fnTime(FunctionContext &ctx)
{
    NUM(h, 0);
    NUM(m, 1);
    NUM(s, 2);
    const double t = (h * 3600 + m * 60 + s) / 86400.0;
    return Value::number(t - std::floor(t));
}

Value datePart(FunctionContext &ctx, int part)
{
    NUM(serial, 0);
    if (serial < 0) {
        return err(Value::Error::Number);
    }
    const bool d1904 = ctx.workbook()->date1904();
    if (!d1904 && int(serial) == 60) { // the phantom 29 Feb 1900
        return Value::number(part == 0 ? 1900 : (part == 1 ? 2 : 29));
    }
    const QDate date = serialToDate(serial, d1904);
    switch (part) {
    case 0:
        return Value::number(date.year());
    case 1:
        return Value::number(date.month());
    default:
        return Value::number(date.day());
    }
}

Value fnYear(FunctionContext &ctx)
{
    return datePart(ctx, 0);
}
Value fnMonth(FunctionContext &ctx)
{
    return datePart(ctx, 1);
}
Value fnDay(FunctionContext &ctx)
{
    return datePart(ctx, 2);
}

Value timePart(FunctionContext &ctx, int divisor, int modulo)
{
    NUM(serial, 0);
    const double frac = serial - std::floor(serial);
    const qint64 seconds = qint64(std::round(frac * 86400.0));
    return Value::number(double((seconds / divisor) % modulo));
}

Value fnHour(FunctionContext &ctx)
{
    return timePart(ctx, 3600, 24);
}
Value fnMinute(FunctionContext &ctx)
{
    return timePart(ctx, 60, 60);
}
Value fnSecond(FunctionContext &ctx)
{
    return timePart(ctx, 1, 60);
}

Value fnWeekday(FunctionContext &ctx)
{
    NUM(serial, 0);
    OPTNUM(type, 1, 1);
    const int dow = serialToDate(serial, ctx.workbook()->date1904()).dayOfWeek(); // 1 = Monday
    switch (int(type)) {
    case 1:
        return Value::number(dow % 7 + 1);
    case 2:
        return Value::number(dow);
    case 3:
        return Value::number(dow - 1);
    default:
        return err(Value::Error::Number);
    }
}

Value fnWeekNum(FunctionContext &ctx)
{
    NUM(serial, 0);
    OPTNUM(type, 1, 1);
    const QDate date = serialToDate(serial, ctx.workbook()->date1904());
    if (int(type) == 21) {
        return Value::number(date.weekNumber());
    }
    const int firstDay = int(type) == 2 ? 1 : 7; // Monday or Sunday
    const QDate jan1(date.year(), 1, 1);
    const int offset = (jan1.dayOfWeek() - firstDay + 7) % 7;
    return Value::number((jan1.daysTo(date) + offset) / 7 + 1);
}

Value fnDays(FunctionContext &ctx)
{
    NUM(end, 0);
    NUM(start, 1);
    return Value::number(std::floor(end) - std::floor(start));
}

Value fnEDate(FunctionContext &ctx)
{
    NUM(serial, 0);
    NUM(months, 1);
    const bool d1904 = ctx.workbook()->date1904();
    return Value::number(dateToSerial(serialToDate(serial, d1904).addMonths(int(months)), d1904));
}

Value fnEOMonth(FunctionContext &ctx)
{
    NUM(serial, 0);
    NUM(months, 1);
    const bool d1904 = ctx.workbook()->date1904();
    QDate d = serialToDate(serial, d1904).addMonths(int(months));
    d = QDate(d.year(), d.month(), d.daysInMonth());
    return Value::number(dateToSerial(d, d1904));
}

Value fnDateDif(FunctionContext &ctx)
{
    NUM(startSerial, 0);
    NUM(endSerial, 1);
    TEXT(unit, 2);
    if (startSerial > endSerial) {
        return err(Value::Error::Number);
    }
    const bool d1904 = ctx.workbook()->date1904();
    const QDate a = serialToDate(startSerial, d1904);
    const QDate b = serialToDate(endSerial, d1904);
    int months = (b.year() - a.year()) * 12 + b.month() - a.month();
    if (b.day() < a.day()) {
        --months;
    }
    const QString u = unit.toUpper();
    if (u == u"D") {
        return Value::number(double(a.daysTo(b)));
    }
    if (u == u"M") {
        return Value::number(months);
    }
    if (u == u"Y") {
        return Value::number(months / 12);
    }
    if (u == u"YM") {
        return Value::number(months % 12);
    }
    if (u == u"MD") {
        QDate anchor = a.addMonths(months);
        return Value::number(double(anchor.daysTo(b)));
    }
    if (u == u"YD") {
        QDate anchor = a.addYears(months / 12);
        return Value::number(double(anchor.daysTo(b)));
    }
    return err(Value::Error::Number);
}

Value fnNetworkDays(FunctionContext &ctx)
{
    NUM(startSerial, 0);
    NUM(endSerial, 1);
    QSet<qint64> holidays;
    if (!ctx.isMissing(2)) {
        ctx.forEachValue(2, [&](const Value &v, bool) {
            if (v.isNumber()) {
                holidays.insert(qint64(v.asNumber()));
            }
            return true;
        });
    }
    const bool d1904 = ctx.workbook()->date1904();
    qint64 a = qint64(startSerial);
    qint64 b = qint64(endSerial);
    const int sign = a <= b ? 1 : -1;
    if (a > b) {
        std::swap(a, b);
    }
    int count = 0;
    for (qint64 s = a; s <= b; ++s) {
        const int dow = serialToDate(double(s), d1904).dayOfWeek();
        if (dow < 6 && !holidays.contains(s)) {
            ++count;
        }
    }
    return Value::number(sign * count);
}

// ---- Financial ----

Value fnPmt(FunctionContext &ctx)
{
    NUM(rate, 0);
    NUM(nper, 1);
    NUM(pv, 2);
    OPTNUM(fv, 3, 0);
    OPTNUM(type, 4, 0);
    if (nper == 0) {
        return err(Value::Error::Number);
    }
    if (rate == 0) {
        return Value::number(-(pv + fv) / nper);
    }
    const double f = std::pow(1 + rate, nper);
    return Value::number(-(rate * (fv + pv * f)) / ((1 + rate * type) * (f - 1)));
}

Value fnFv(FunctionContext &ctx)
{
    NUM(rate, 0);
    NUM(nper, 1);
    NUM(pmt, 2);
    OPTNUM(pv, 3, 0);
    OPTNUM(type, 4, 0);
    if (rate == 0) {
        return Value::number(-(pv + pmt * nper));
    }
    const double f = std::pow(1 + rate, nper);
    return Value::number(-(pv * f + pmt * (1 + rate * type) * (f - 1) / rate));
}

Value fnPv(FunctionContext &ctx)
{
    NUM(rate, 0);
    NUM(nper, 1);
    NUM(pmt, 2);
    OPTNUM(fv, 3, 0);
    OPTNUM(type, 4, 0);
    if (rate == 0) {
        return Value::number(-(fv + pmt * nper));
    }
    const double f = std::pow(1 + rate, nper);
    return Value::number(-(fv + pmt * (1 + rate * type) * (f - 1) / rate) / f);
}

Value fnNper(FunctionContext &ctx)
{
    NUM(rate, 0);
    NUM(pmt, 1);
    NUM(pv, 2);
    OPTNUM(fv, 3, 0);
    OPTNUM(type, 4, 0);
    if (rate == 0) {
        if (pmt == 0) {
            return err(Value::Error::Number);
        }
        return Value::number(-(pv + fv) / pmt);
    }
    const double z = pmt * (1 + rate * type) / rate;
    const double num = z - fv;
    const double den = pv + z;
    if (num / den <= 0) {
        return err(Value::Error::Number);
    }
    return Value::number(std::log(num / den) / std::log(1 + rate));
}

Value fnNpv(FunctionContext &ctx)
{
    NUM(rate, 0);
    double result = 0;
    int period = 1;
    Value error;
    for (int i = 1; i < ctx.count() && error.isEmpty(); ++i) {
        ctx.forEachValue(i, [&](const Value &v, bool direct) {
            if (v.isError()) {
                error = v;
                return false;
            }
            if (v.isNumber() || (direct && v.isBoolean())) {
                result += v.asNumber() / std::pow(1 + rate, period++);
            }
            return true;
        });
    }
    return error.isEmpty() ? Value::number(result) : error;
}

#undef NUM
#undef OPTNUM
#undef TEXT

QList<FunctionInfo> buildTable()
{
    QList<FunctionInfo> t = {
        // Math & Trig
        {"ABS", fnAbs, 1, 1, Cat::MathTrig, "ABS(number)", kli18n("Returns the absolute value of a number.")},
        {"ACOS", fnAcos, 1, 1, Cat::MathTrig, "ACOS(number)", kli18n("Returns the arccosine of a number.")},
        {"ASIN", fnAsin, 1, 1, Cat::MathTrig, "ASIN(number)", kli18n("Returns the arcsine of a number.")},
        {"ATAN", fnAtan, 1, 1, Cat::MathTrig, "ATAN(number)", kli18n("Returns the arctangent of a number.")},
        {"ATAN2", fnAtan2, 2, 2, Cat::MathTrig, "ATAN2(x_num, y_num)", kli18n("Returns the arctangent from x- and y-coordinates.")},
        {"CEILING", fnCeiling, 1, 2, Cat::MathTrig, "CEILING(number, significance)", kli18n("Rounds a number up to the nearest multiple of significance.")},
        {"CEILING.MATH",
         fnCeilingMath,
         1,
         3,
         Cat::MathTrig,
         "CEILING.MATH(number, [significance], [mode])",
         kli18n("Rounds a number up to the nearest integer or multiple of significance.")},
        {"COMBIN", fnCombin, 2, 2, Cat::MathTrig, "COMBIN(number, number_chosen)", kli18n("Returns the number of combinations for a given number of items.")},
        {"COS", fnCos, 1, 1, Cat::MathTrig, "COS(number)", kli18n("Returns the cosine of a number.")},
        {"DEGREES", fnDegrees, 1, 1, Cat::MathTrig, "DEGREES(angle)", kli18n("Converts radians to degrees.")},
        {"EVEN", fnEven, 1, 1, Cat::MathTrig, "EVEN(number)", kli18n("Rounds a number up to the nearest even integer.")},
        {"EXP", fnExp, 1, 1, Cat::MathTrig, "EXP(number)", kli18n("Returns e raised to the power of a number.")},
        {"FACT", fnFact, 1, 1, Cat::MathTrig, "FACT(number)", kli18n("Returns the factorial of a number.")},
        {"FLOOR", fnFloor, 1, 2, Cat::MathTrig, "FLOOR(number, significance)", kli18n("Rounds a number down toward zero.")},
        {"FLOOR.MATH",
         fnFloorMath,
         1,
         3,
         Cat::MathTrig,
         "FLOOR.MATH(number, [significance], [mode])",
         kli18n("Rounds a number down to the nearest integer or multiple of significance.")},
        {"GCD", fnGcd, 1, -1, Cat::MathTrig, "GCD(number1, [number2], …)", kli18n("Returns the greatest common divisor.")},
        {"INT", fnInt, 1, 1, Cat::MathTrig, "INT(number)", kli18n("Rounds a number down to the nearest integer.")},
        {"LCM", fnLcm, 1, -1, Cat::MathTrig, "LCM(number1, [number2], …)", kli18n("Returns the least common multiple.")},
        {"LN", fnLn, 1, 1, Cat::MathTrig, "LN(number)", kli18n("Returns the natural logarithm of a number.")},
        {"LOG", fnLog, 1, 2, Cat::MathTrig, "LOG(number, [base])", kli18n("Returns the logarithm of a number to the specified base.")},
        {"LOG10", fnLog10, 1, 1, Cat::MathTrig, "LOG10(number)", kli18n("Returns the base-10 logarithm of a number.")},
        {"MOD", fnMod, 2, 2, Cat::MathTrig, "MOD(number, divisor)", kli18n("Returns the remainder from division.")},
        {"MROUND", fnMRound, 2, 2, Cat::MathTrig, "MROUND(number, multiple)", kli18n("Returns a number rounded to the desired multiple.")},
        {"ODD", fnOdd, 1, 1, Cat::MathTrig, "ODD(number)", kli18n("Rounds a number up to the nearest odd integer.")},
        {"PI", fnPi, 0, 0, Cat::MathTrig, "PI()", kli18n("Returns the value of pi.")},
        {"POWER", fnPower, 2, 2, Cat::MathTrig, "POWER(number, power)", kli18n("Returns the result of a number raised to a power.")},
        {"PRODUCT", fnProduct, 1, -1, Cat::MathTrig, "PRODUCT(number1, [number2], …)", kli18n("Multiplies its arguments.")},
        {"QUOTIENT", fnQuotient, 2, 2, Cat::MathTrig, "QUOTIENT(numerator, denominator)", kli18n("Returns the integer portion of a division.")},
        {"RADIANS", fnRadians, 1, 1, Cat::MathTrig, "RADIANS(angle)", kli18n("Converts degrees to radians.")},
        {"RAND", fnRand, 0, 0, Cat::MathTrig, "RAND()", kli18n("Returns a random number between 0 and 1."), true},
        {"RANDBETWEEN",
         fnRandBetween,
         2,
         2,
         Cat::MathTrig,
         "RANDBETWEEN(bottom, top)",
         kli18n("Returns a random integer between the numbers you specify."),
         true},
        {"ROUND", fnRound, 1, 2, Cat::MathTrig, "ROUND(number, num_digits)", kli18n("Rounds a number to a specified number of digits.")},
        {"ROUNDDOWN", fnRoundDown, 1, 2, Cat::MathTrig, "ROUNDDOWN(number, num_digits)", kli18n("Rounds a number down, toward zero.")},
        {"ROUNDUP", fnRoundUp, 1, 2, Cat::MathTrig, "ROUNDUP(number, num_digits)", kli18n("Rounds a number up, away from zero.")},
        {"SIGN", fnSign, 1, 1, Cat::MathTrig, "SIGN(number)", kli18n("Returns the sign of a number.")},
        {"SIN", fnSin, 1, 1, Cat::MathTrig, "SIN(number)", kli18n("Returns the sine of the given angle.")},
        {"SQRT", fnSqrt, 1, 1, Cat::MathTrig, "SQRT(number)", kli18n("Returns a positive square root.")},
        {"SUM", fnSum, 1, -1, Cat::MathTrig, "SUM(number1, [number2], …)", kli18n("Adds its arguments.")},
        {"SUMIF", fnSumIf, 2, 3, Cat::MathTrig, "SUMIF(range, criteria, [sum_range])", kli18n("Adds the cells specified by a given criteria.")},
        {"SUMIFS",
         fnSumIfs,
         3,
         -1,
         Cat::MathTrig,
         "SUMIFS(sum_range, criteria_range1, criteria1, …)",
         kli18n("Adds the cells in a range that meet multiple criteria.")},
        {"SUMPRODUCT",
         fnSumProduct,
         1,
         -1,
         Cat::MathTrig,
         "SUMPRODUCT(array1, [array2], …)",
         kli18n("Returns the sum of the products of corresponding array components.")},
        {"SUMSQ", fnSumSq, 1, -1, Cat::MathTrig, "SUMSQ(number1, [number2], …)", kli18n("Returns the sum of the squares of the arguments.")},
        {"TAN", fnTan, 1, 1, Cat::MathTrig, "TAN(number)", kli18n("Returns the tangent of a number.")},
        {"TRUNC", fnTrunc, 1, 2, Cat::MathTrig, "TRUNC(number, [num_digits])", kli18n("Truncates a number to an integer.")},

        // Statistical
        {"AVERAGE", fnAverage, 1, -1, Cat::Statistical, "AVERAGE(number1, [number2], …)", kli18n("Returns the average of its arguments.")},
        {"AVERAGEA",
         fnAverageA,
         1,
         -1,
         Cat::Statistical,
         "AVERAGEA(value1, [value2], …)",
         kli18n("Returns the average of its arguments, including numbers, text, and logical values.")},
        {"AVERAGEIF",
         fnAverageIf,
         2,
         3,
         Cat::Statistical,
         "AVERAGEIF(range, criteria, [average_range])",
         kli18n("Returns the average of all the cells in a range that meet a given criteria.")},
        {"AVERAGEIFS",
         fnAverageIfs,
         3,
         -1,
         Cat::Statistical,
         "AVERAGEIFS(average_range, criteria_range1, criteria1, …)",
         kli18n("Returns the average of all cells that meet multiple criteria.")},
        {"COUNT", fnCount, 1, -1, Cat::Statistical, "COUNT(value1, [value2], …)", kli18n("Counts how many numbers are in the list of arguments.")},
        {"COUNTA", fnCountA, 1, -1, Cat::Statistical, "COUNTA(value1, [value2], …)", kli18n("Counts how many values are in the list of arguments.")},
        {"COUNTBLANK", fnCountBlank, 1, 1, Cat::Statistical, "COUNTBLANK(range)", kli18n("Counts the number of blank cells within a range.")},
        {"COUNTIF",
         fnCountIf,
         2,
         2,
         Cat::Statistical,
         "COUNTIF(range, criteria)",
         kli18n("Counts the number of cells within a range that meet the given criteria.")},
        {"COUNTIFS",
         fnCountIfs,
         2,
         -1,
         Cat::Statistical,
         "COUNTIFS(criteria_range1, criteria1, …)",
         kli18n("Counts the number of cells within a range that meet multiple criteria.")},
        {"LARGE", fnLarge, 2, 2, Cat::Statistical, "LARGE(array, k)", kli18n("Returns the k-th largest value in a data set.")},
        {"MAX", fnMax, 1, -1, Cat::Statistical, "MAX(number1, [number2], …)", kli18n("Returns the maximum value in a list of arguments.")},
        {"MAXIFS",
         fnMaxIfs,
         3,
         -1,
         Cat::Statistical,
         "MAXIFS(max_range, criteria_range1, criteria1, …)",
         kli18n("Returns the maximum value among cells specified by a given set of conditions or criteria.")},
        {"MEDIAN", fnMedian, 1, -1, Cat::Statistical, "MEDIAN(number1, [number2], …)", kli18n("Returns the median of the given numbers.")},
        {"MIN", fnMin, 1, -1, Cat::Statistical, "MIN(number1, [number2], …)", kli18n("Returns the minimum value in a list of arguments.")},
        {"MINIFS",
         fnMinIfs,
         3,
         -1,
         Cat::Statistical,
         "MINIFS(min_range, criteria_range1, criteria1, …)",
         kli18n("Returns the minimum value among cells specified by a given set of conditions or criteria.")},
        {"MODE", fnMode, 1, -1, Cat::Statistical, "MODE(number1, [number2], …)", kli18n("Returns the most common value in a data set.")},
        {"MODE.SNGL", fnMode, 1, -1, Cat::Statistical, "MODE.SNGL(number1, [number2], …)", kli18n("Returns the most common value in a data set.")},
        {"RANK", fnRank, 2, 3, Cat::Statistical, "RANK(number, ref, [order])", kli18n("Returns the rank of a number in a list of numbers.")},
        {"RANK.EQ", fnRank, 2, 3, Cat::Statistical, "RANK.EQ(number, ref, [order])", kli18n("Returns the rank of a number in a list of numbers.")},
        {"SMALL", fnSmall, 2, 2, Cat::Statistical, "SMALL(array, k)", kli18n("Returns the k-th smallest value in a data set.")},
        {"STDEV", fnStdevS, 1, -1, Cat::Statistical, "STDEV(number1, [number2], …)", kli18n("Estimates standard deviation based on a sample.")},
        {"STDEV.P",
         fnStdevP,
         1,
         -1,
         Cat::Statistical,
         "STDEV.P(number1, [number2], …)",
         kli18n("Calculates standard deviation based on the entire population.")},
        {"STDEV.S", fnStdevS, 1, -1, Cat::Statistical, "STDEV.S(number1, [number2], …)", kli18n("Estimates standard deviation based on a sample.")},
        {"STDEVP", fnStdevP, 1, -1, Cat::Statistical, "STDEVP(number1, [number2], …)", kli18n("Calculates standard deviation based on the entire population.")},
        {"VAR", fnVarS, 1, -1, Cat::Statistical, "VAR(number1, [number2], …)", kli18n("Estimates variance based on a sample.")},
        {"VAR.P", fnVarP, 1, -1, Cat::Statistical, "VAR.P(number1, [number2], …)", kli18n("Calculates variance based on the entire population.")},
        {"VAR.S", fnVarS, 1, -1, Cat::Statistical, "VAR.S(number1, [number2], …)", kli18n("Estimates variance based on a sample.")},
        {"VARP", fnVarP, 1, -1, Cat::Statistical, "VARP(number1, [number2], …)", kli18n("Calculates variance based on the entire population.")},

        // Logical
        {"AND", fnAnd, 1, -1, Cat::Logical, "AND(logical1, [logical2], …)", kli18n("Returns TRUE if all of its arguments are TRUE.")},
        {"FALSE", fnFalse, 0, 0, Cat::Logical, "FALSE()", kli18n("Returns the logical value FALSE.")},
        {"IF",
         fnIf,
         1,
         3,
         Cat::Logical,
         "IF(logical_test, [value_if_true], [value_if_false])",
         kli18n("Checks whether a condition is met, and returns one value if TRUE, and another value if FALSE.")},
        {"IFERROR",
         fnIfError,
         2,
         2,
         Cat::Logical,
         "IFERROR(value, value_if_error)",
         kli18n("Returns value_if_error if expression is an error and the value of the expression itself otherwise.")},
        {"IFNA",
         fnIfNa,
         2,
         2,
         Cat::Logical,
         "IFNA(value, value_if_na)",
         kli18n("Returns the value you specify if the expression resolves to #N/A, otherwise returns the result of the expression.")},
        {"IFS",
         fnIfs,
         2,
         -1,
         Cat::Logical,
         "IFS(logical_test1, value_if_true1, …)",
         kli18n("Checks whether one or more conditions are met and returns a value corresponding to the first TRUE condition.")},
        {"NOT", fnNot, 1, 1, Cat::Logical, "NOT(logical)", kli18n("Reverses the logic of its argument.")},
        {"OR", fnOr, 1, -1, Cat::Logical, "OR(logical1, [logical2], …)", kli18n("Returns TRUE if any argument is TRUE.")},
        {"SWITCH",
         fnSwitch,
         3,
         -1,
         Cat::Logical,
         "SWITCH(expression, value1, result1, …, [default])",
         kli18n("Evaluates an expression against a list of values and returns the result corresponding to the first matching value.")},
        {"TRUE", fnTrue, 0, 0, Cat::Logical, "TRUE()", kli18n("Returns the logical value TRUE.")},
        {"XOR", fnXor, 1, -1, Cat::Logical, "XOR(logical1, [logical2], …)", kli18n("Returns a logical exclusive OR of all arguments.")},

        // Information
        {"ISBLANK", fnIsBlank, 1, 1, Cat::Information, "ISBLANK(value)", kli18n("Returns TRUE if the value is blank.")},
        {"ISERR", fnIsErr, 1, 1, Cat::Information, "ISERR(value)", kli18n("Returns TRUE if the value is any error value except #N/A.")},
        {"ISERROR", fnIsError, 1, 1, Cat::Information, "ISERROR(value)", kli18n("Returns TRUE if the value is any error value.")},
        {"ISEVEN", fnIsEven, 1, 1, Cat::Information, "ISEVEN(number)", kli18n("Returns TRUE if the number is even.")},
        {"ISLOGICAL", fnIsLogical, 1, 1, Cat::Information, "ISLOGICAL(value)", kli18n("Returns TRUE if the value is a logical value.")},
        {"ISNA", fnIsNa, 1, 1, Cat::Information, "ISNA(value)", kli18n("Returns TRUE if the value is the #N/A error value.")},
        {"ISNONTEXT", fnIsNonText, 1, 1, Cat::Information, "ISNONTEXT(value)", kli18n("Returns TRUE if the value is not text.")},
        {"ISNUMBER", fnIsNumber, 1, 1, Cat::Information, "ISNUMBER(value)", kli18n("Returns TRUE if the value is a number.")},
        {"ISODD", fnIsOdd, 1, 1, Cat::Information, "ISODD(number)", kli18n("Returns TRUE if the number is odd.")},
        {"ISTEXT", fnIsText, 1, 1, Cat::Information, "ISTEXT(value)", kli18n("Returns TRUE if the value is text.")},
        {"N", fnN, 1, 1, Cat::Information, "N(value)", kli18n("Returns a value converted to a number.")},
        {"NA", fnNa, 0, 0, Cat::Information, "NA()", kli18n("Returns the error value #N/A.")},

        // Lookup & Reference
        {"CHOOSE", fnChoose, 2, -1, Cat::LookupReference, "CHOOSE(index_num, value1, [value2], …)", kli18n("Chooses a value from a list of values.")},
        {"COLUMN", fnColumn, 0, 1, Cat::LookupReference, "COLUMN([reference])", kli18n("Returns the column number of a reference.")},
        {"COLUMNS", fnColumns, 1, 1, Cat::LookupReference, "COLUMNS(array)", kli18n("Returns the number of columns in a reference.")},
        {"HLOOKUP",
         fnHLookup,
         3,
         4,
         Cat::LookupReference,
         "HLOOKUP(lookup_value, table_array, row_index_num, [range_lookup])",
         kli18n("Looks in the top row of an array and returns the value of the indicated cell.")},
        {"INDEX",
         fnIndex,
         2,
         3,
         Cat::LookupReference,
         "INDEX(array, row_num, [column_num])",
         kli18n("Uses an index to choose a value from a reference or array.")},
        {"MATCH", fnMatch, 2, 3, Cat::LookupReference, "MATCH(lookup_value, lookup_array, [match_type])", kli18n("Looks up values in a reference or array.")},
        {"ROW", fnRow, 0, 1, Cat::LookupReference, "ROW([reference])", kli18n("Returns the row number of a reference.")},
        {"ROWS", fnRows, 1, 1, Cat::LookupReference, "ROWS(array)", kli18n("Returns the number of rows in a reference.")},
        {"VLOOKUP",
         fnVLookup,
         3,
         4,
         Cat::LookupReference,
         "VLOOKUP(lookup_value, table_array, col_index_num, [range_lookup])",
         kli18n("Looks in the first column of an array and moves across the row to return the value of a cell.")},
        {"XLOOKUP",
         fnXLookup,
         3,
         5,
         Cat::LookupReference,
         "XLOOKUP(lookup_value, lookup_array, return_array, [if_not_found], [match_mode])",
         kli18n("Searches a range or an array for a match and returns the corresponding item from a second range or array.")},

        // Text
        {"CHAR", fnChar, 1, 1, Cat::Text, "CHAR(number)", kli18n("Returns the character specified by the code number.")},
        {"CLEAN", fnClean, 1, 1, Cat::Text, "CLEAN(text)", kli18n("Removes all nonprintable characters from text.")},
        {"CODE", fnCode, 1, 1, Cat::Text, "CODE(text)", kli18n("Returns a numeric code for the first character in a text string.")},
        {"CONCAT", fnConcat, 1, -1, Cat::Text, "CONCAT(text1, [text2], …)", kli18n("Concatenates a list or range of text strings.")},
        {"CONCATENATE", fnConcatenate, 1, -1, Cat::Text, "CONCATENATE(text1, [text2], …)", kli18n("Joins several text strings into one text string.")},
        {"EXACT", fnExact, 2, 2, Cat::Text, "EXACT(text1, text2)", kli18n("Checks whether two text strings are exactly the same.")},
        {"FIND",
         fnFind,
         2,
         3,
         Cat::Text,
         "FIND(find_text, within_text, [start_num])",
         kli18n("Returns the starting position of one text string within another (case-sensitive).")},
        {"LEFT", fnLeft, 1, 2, Cat::Text, "LEFT(text, [num_chars])", kli18n("Returns the specified number of characters from the start of a text string.")},
        {"LEN", fnLen, 1, 1, Cat::Text, "LEN(text)", kli18n("Returns the number of characters in a text string.")},
        {"LOWER", fnLower, 1, 1, Cat::Text, "LOWER(text)", kli18n("Converts all letters in a text string to lowercase.")},
        {"MID",
         fnMid,
         3,
         3,
         Cat::Text,
         "MID(text, start_num, num_chars)",
         kli18n("Returns the characters from the middle of a text string, given a starting position and length.")},
        {"PROPER", fnProper, 1, 1, Cat::Text, "PROPER(text)", kli18n("Capitalizes the first letter in each word of a text string.")},
        {"REPLACE",
         fnReplace,
         4,
         4,
         Cat::Text,
         "REPLACE(old_text, start_num, num_chars, new_text)",
         kli18n("Replaces part of a text string with a different text string.")},
        {"REPT", fnRept, 2, 2, Cat::Text, "REPT(text, number_times)", kli18n("Repeats text a given number of times.")},
        {"RIGHT", fnRight, 1, 2, Cat::Text, "RIGHT(text, [num_chars])", kli18n("Returns the specified number of characters from the end of a text string.")},
        {"SEARCH",
         fnSearch,
         2,
         3,
         Cat::Text,
         "SEARCH(find_text, within_text, [start_num])",
         kli18n("Returns the position of one text string within another (not case-sensitive, wildcards allowed).")},
        {"SUBSTITUTE",
         fnSubstitute,
         3,
         4,
         Cat::Text,
         "SUBSTITUTE(text, old_text, new_text, [instance_num])",
         kli18n("Replaces existing text with new text in a text string.")},
        {"T", fnT, 1, 1, Cat::Text, "T(value)", kli18n("Returns the text referred to by value.")},
        {"TEXT", fnText, 2, 2, Cat::Text, "TEXT(value, format_text)", kli18n("Converts a value to text in a specific number format.")},
        {"TEXTJOIN",
         fnTextJoin,
         3,
         -1,
         Cat::Text,
         "TEXTJOIN(delimiter, ignore_empty, text1, …)",
         kli18n("Concatenates a list or range of text strings using a delimiter.")},
        {"TRIM", fnTrim, 1, 1, Cat::Text, "TRIM(text)", kli18n("Removes extra spaces from text.")},
        {"UPPER", fnUpper, 1, 1, Cat::Text, "UPPER(text)", kli18n("Converts text to uppercase.")},
        {"VALUE", fnValue, 1, 1, Cat::Text, "VALUE(text)", kli18n("Converts a text argument to a number.")},

        // Date & Time
        {"DATE", fnDate, 3, 3, Cat::DateTime, "DATE(year, month, day)", kli18n("Returns the serial number of a particular date.")},
        {"DATEDIF",
         fnDateDif,
         3,
         3,
         Cat::DateTime,
         "DATEDIF(start_date, end_date, unit)",
         kli18n("Calculates the number of days, months, or years between two dates.")},
        {"DAY", fnDay, 1, 1, Cat::DateTime, "DAY(serial_number)", kli18n("Converts a serial number to a day of the month.")},
        {"DAYS", fnDays, 2, 2, Cat::DateTime, "DAYS(end_date, start_date)", kli18n("Returns the number of days between two dates.")},
        {"EDATE",
         fnEDate,
         2,
         2,
         Cat::DateTime,
         "EDATE(start_date, months)",
         kli18n("Returns the serial number of the date that is the indicated number of months before or after the start date.")},
        {"EOMONTH",
         fnEOMonth,
         2,
         2,
         Cat::DateTime,
         "EOMONTH(start_date, months)",
         kli18n("Returns the serial number of the last day of the month before or after a specified number of months.")},
        {"HOUR", fnHour, 1, 1, Cat::DateTime, "HOUR(serial_number)", kli18n("Converts a serial number to an hour.")},
        {"MINUTE", fnMinute, 1, 1, Cat::DateTime, "MINUTE(serial_number)", kli18n("Converts a serial number to a minute.")},
        {"MONTH", fnMonth, 1, 1, Cat::DateTime, "MONTH(serial_number)", kli18n("Converts a serial number to a month.")},
        {"NETWORKDAYS",
         fnNetworkDays,
         2,
         3,
         Cat::DateTime,
         "NETWORKDAYS(start_date, end_date, [holidays])",
         kli18n("Returns the number of whole workdays between two dates.")},
        {"NOW", fnNow, 0, 0, Cat::DateTime, "NOW()", kli18n("Returns the serial number of the current date and time."), true},
        {"SECOND", fnSecond, 1, 1, Cat::DateTime, "SECOND(serial_number)", kli18n("Converts a serial number to a second.")},
        {"TIME", fnTime, 3, 3, Cat::DateTime, "TIME(hour, minute, second)", kli18n("Returns the serial number of a particular time.")},
        {"TODAY", fnToday, 0, 0, Cat::DateTime, "TODAY()", kli18n("Returns the serial number of today's date."), true},
        {"WEEKDAY", fnWeekday, 1, 2, Cat::DateTime, "WEEKDAY(serial_number, [return_type])", kli18n("Converts a serial number to a day of the week.")},
        {"WEEKNUM",
         fnWeekNum,
         1,
         2,
         Cat::DateTime,
         "WEEKNUM(serial_number, [return_type])",
         kli18n("Converts a serial number to a number representing where the week falls numerically with a year.")},
        {"YEAR", fnYear, 1, 1, Cat::DateTime, "YEAR(serial_number)", kli18n("Converts a serial number to a year.")},

        // Financial
        {"FV",
         fnFv,
         3,
         5,
         Cat::Financial,
         "FV(rate, nper, pmt, [pv], [type])",
         kli18n("Returns the future value of an investment based on periodic, constant payments and a constant interest rate.")},
        {"NPER", fnNper, 3, 5, Cat::Financial, "NPER(rate, pmt, pv, [fv], [type])", kli18n("Returns the number of periods for an investment.")},
        {"NPV",
         fnNpv,
         2,
         -1,
         Cat::Financial,
         "NPV(rate, value1, [value2], …)",
         kli18n("Returns the net present value of an investment based on a series of periodic cash flows and a discount rate.")},
        {"PMT",
         fnPmt,
         3,
         5,
         Cat::Financial,
         "PMT(rate, nper, pv, [fv], [type])",
         kli18n("Calculates the payment for a loan based on constant payments and a constant interest rate.")},
        {"PV", fnPv, 3, 5, Cat::Financial, "PV(rate, nper, pmt, [fv], [type])", kli18n("Returns the present value of an investment.")},
    };
    std::sort(t.begin(), t.end(), [](const FunctionInfo &a, const FunctionInfo &b) {
        return qstrcmp(a.name, b.name) < 0;
    });
    return t;
}

} // namespace

const QList<FunctionInfo> &functions()
{
    static const QList<FunctionInfo> table = buildTable();
    return table;
}

const FunctionInfo *findFunction(const QString &upperCaseName)
{
    static const QHash<QString, const FunctionInfo *> index = [] {
        QHash<QString, const FunctionInfo *> h;
        for (const FunctionInfo &f : functions()) {
            h.insert(QString::fromLatin1(f.name), &f);
        }
        return h;
    }();
    return index.value(upperCaseName, nullptr);
}

bool isFutureFunction(const QString &upperCaseName)
{
    static const QSet<QString> future = {
        QStringLiteral("CEILING.MATH"),
        QStringLiteral("FLOOR.MATH"),
        QStringLiteral("CONCAT"),
        QStringLiteral("TEXTJOIN"),
        QStringLiteral("IFS"),
        QStringLiteral("IFNA"),
        QStringLiteral("SWITCH"),
        QStringLiteral("XOR"),
        QStringLiteral("MAXIFS"),
        QStringLiteral("MINIFS"),
        QStringLiteral("XLOOKUP"),
        QStringLiteral("STDEV.S"),
        QStringLiteral("STDEV.P"),
        QStringLiteral("VAR.S"),
        QStringLiteral("VAR.P"),
        QStringLiteral("MODE.SNGL"),
        QStringLiteral("RANK.EQ"),
        QStringLiteral("DAYS"),
    };
    return future.contains(upperCaseName);
}

} // namespace Formula
