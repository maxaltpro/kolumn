/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef VALUE_H
#define VALUE_H

#include <QString>

/**
 * The value held by a cell, or produced by evaluating a formula.
 *
 * Mirrors the value model shared by Microsoft Excel and OpenFormula: empty, number,
 * text, boolean or error. Dates and times are numbers (serial day counts);
 * their date-ness is purely a matter of the cell's number format.
 */
class Value
{
public:
    enum class Type {
        Empty,
        Number,
        Text,
        Boolean,
        Error,
    };

    enum class Error {
        None,
        Null, ///< #NULL!
        DivisionByZero, ///< #DIV/0!
        Value, ///< #VALUE!
        Reference, ///< #REF!
        Name, ///< #NAME?
        Number, ///< #NUM!
        NotAvailable, ///< #N/A
    };

    Value() = default;

    static Value number(double n);
    static Value text(const QString &s);
    static Value boolean(bool b);
    static Value error(Error e);

    Type type() const
    {
        return m_type;
    }
    bool isEmpty() const
    {
        return m_type == Type::Empty;
    }
    bool isNumber() const
    {
        return m_type == Type::Number;
    }
    bool isText() const
    {
        return m_type == Type::Text;
    }
    bool isBoolean() const
    {
        return m_type == Type::Boolean;
    }
    bool isError() const
    {
        return m_type == Type::Error;
    }

    double asNumber() const
    {
        return m_number;
    }
    bool asBoolean() const
    {
        return m_number != 0.0;
    }
    const QString &asText() const
    {
        return m_text;
    }
    Error asError() const
    {
        return m_error;
    }

    /**
     * Coerces to a number following spreadsheet rules: empty → 0,
     * booleans → 0/1, numeric text → its value. Sets @p ok to false
     * for non-numeric text and errors.
     */
    double toNumber(bool *ok = nullptr) const;

    /// Coerces to text using the canonical (locale-independent) representation.
    QString toText() const;

    /// Coerces to boolean; @p ok is false for non-boolean text and errors.
    bool toBoolean(bool *ok = nullptr) const;

    /// "#DIV/0!" etc.
    static QString errorString(Error e);
    /// Parses "#DIV/0!" etc.; returns Error::None if not an error literal.
    static Error errorFromString(QStringView s);

    /// Formats a number the way the "General" format does in the C locale.
    static QString numberToString(double n);

    friend bool operator==(const Value &a, const Value &b);

private:
    Type m_type = Type::Empty;
    Error m_error = Error::None;
    double m_number = 0.0;
    QString m_text;
};

#endif // VALUE_H
