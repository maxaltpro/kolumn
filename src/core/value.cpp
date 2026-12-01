/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "value.h"

#include "cellreference.h"

#include <cmath>

Value Value::number(double n)
{
    if (!std::isfinite(n)) {
        return error(Error::Number);
    }
    Value v;
    v.m_type = Type::Number;
    v.m_number = n;
    return v;
}

Value Value::text(const QString &s)
{
    Value v;
    v.m_type = Type::Text;
    // Microsoft Excel's per-cell limit; also protects rendering and memory against hostile files.
    v.m_text = s.size() > SheetLimits::MaxTextLength ? s.left(SheetLimits::MaxTextLength) : s;
    return v;
}

Value Value::boolean(bool b)
{
    Value v;
    v.m_type = Type::Boolean;
    v.m_number = b ? 1.0 : 0.0;
    return v;
}

Value Value::error(Error e)
{
    Value v;
    v.m_type = Type::Error;
    v.m_error = e;
    return v;
}

double Value::toNumber(bool *ok) const
{
    bool success = true;
    double result = 0.0;
    switch (m_type) {
    case Type::Empty:
        break;
    case Type::Number:
    case Type::Boolean:
        result = m_number;
        break;
    case Type::Text: {
        const QString trimmed = m_text.trimmed();
        if (trimmed.isEmpty()) {
            success = false;
            break;
        }
        if (trimmed.endsWith(u'%')) {
            result = trimmed.chopped(1).toDouble(&success) / 100.0;
        } else {
            result = trimmed.toDouble(&success);
        }
        break;
    }
    case Type::Error:
        success = false;
        break;
    }
    if (ok) {
        *ok = success;
    }
    return success ? result : 0.0;
}

QString Value::toText() const
{
    switch (m_type) {
    case Type::Empty:
        return QString();
    case Type::Number:
        return numberToString(m_number);
    case Type::Text:
        return m_text;
    case Type::Boolean:
        return m_number != 0.0 ? QStringLiteral("TRUE") : QStringLiteral("FALSE");
    case Type::Error:
        return errorString(m_error);
    }
    return QString();
}

bool Value::toBoolean(bool *ok) const
{
    bool success = true;
    bool result = false;
    switch (m_type) {
    case Type::Empty:
        break;
    case Type::Number:
    case Type::Boolean:
        result = m_number != 0.0;
        break;
    case Type::Text:
        if (m_text.compare(QLatin1String("TRUE"), Qt::CaseInsensitive) == 0) {
            result = true;
        } else if (m_text.compare(QLatin1String("FALSE"), Qt::CaseInsensitive) != 0) {
            success = false;
        }
        break;
    case Type::Error:
        success = false;
        break;
    }
    if (ok) {
        *ok = success;
    }
    return result;
}

QString Value::errorString(Error e)
{
    switch (e) {
    case Error::None:
        return QString();
    case Error::Null:
        return QStringLiteral("#NULL!");
    case Error::DivisionByZero:
        return QStringLiteral("#DIV/0!");
    case Error::Value:
        return QStringLiteral("#VALUE!");
    case Error::Reference:
        return QStringLiteral("#REF!");
    case Error::Name:
        return QStringLiteral("#NAME?");
    case Error::Number:
        return QStringLiteral("#NUM!");
    case Error::NotAvailable:
        return QStringLiteral("#N/A");
    }
    return QString();
}

Value::Error Value::errorFromString(QStringView s)
{
    static const struct {
        const char16_t *text;
        Error error;
    } table[] = {
        {u"#NULL!", Error::Null},
        {u"#DIV/0!", Error::DivisionByZero},
        {u"#VALUE!", Error::Value},
        {u"#REF!", Error::Reference},
        {u"#NAME?", Error::Name},
        {u"#NUM!", Error::Number},
        {u"#N/A", Error::NotAvailable},
    };
    for (const auto &entry : table) {
        if (s.compare(QStringView(entry.text), Qt::CaseInsensitive) == 0) {
            return entry.error;
        }
    }
    return Error::None;
}

QString Value::numberToString(double n)
{
    if (n == 0.0) {
        return QStringLiteral("0");
    }
    // Microsoft Excel shows up to 15 significant digits.
    QString s = QString::number(n, 'g', 15);
    if (s.contains(u'e')) {
        // Normalise exponent form to Microsoft Excel style: 1.5E+20
        s = QString::number(n, 'E', 14);
        const qsizetype e = s.indexOf(u'E');
        QString mantissa = s.left(e);
        if (mantissa.contains(u'.')) {
            while (mantissa.endsWith(u'0')) {
                mantissa.chop(1);
            }
            if (mantissa.endsWith(u'.')) {
                mantissa.chop(1);
            }
        }
        QString exponent = s.mid(e + 1);
        const QChar sign = exponent.front();
        exponent.remove(0, 1);
        while (exponent.size() > 2 && exponent.front() == u'0') {
            exponent.remove(0, 1);
        }
        s = mantissa + u'E' + sign + exponent;
    }
    return s;
}

bool operator==(const Value &a, const Value &b)
{
    if (a.m_type != b.m_type) {
        return false;
    }
    switch (a.m_type) {
    case Value::Type::Empty:
        return true;
    case Value::Type::Number:
    case Value::Type::Boolean:
        return a.m_number == b.m_number;
    case Value::Type::Text:
        return a.m_text == b.m_text;
    case Value::Type::Error:
        return a.m_error == b.m_error;
    }
    return false;
}
