/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "tokenizer.h"

#include <QLocale>

namespace Formula
{

CellRange Token::range() const
{
    switch (referenceKind) {
    case ReferenceKind::Cell:
        return CellRange(first);
    case ReferenceKind::Range:
        return CellRange(std::min(first.row, second.row),
                         std::min(first.column, second.column),
                         std::max(first.row, second.row),
                         std::max(first.column, second.column));
    case ReferenceKind::Columns:
        return CellRange(0, std::min(first.column, second.column), SheetLimits::MaxRows - 1, std::max(first.column, second.column));
    case ReferenceKind::Rows:
        return CellRange(std::min(first.row, second.row), 0, std::max(first.row, second.row), SheetLimits::MaxColumns - 1);
    }
    return {};
}

static QString columnPart(int column, bool absolute)
{
    return (absolute ? QStringLiteral("$") : QString()) + CellReference::columnName(column);
}

static QString rowPart(int row, bool absolute)
{
    return (absolute ? QStringLiteral("$") : QString()) + QString::number(row + 1);
}

QString Token::toString() const
{
    switch (type) {
    case Type::Number:
    case Type::Whitespace:
    case Type::Invalid:
    case Type::Function:
    case Type::Name:
    case Type::Operator:
        return text;
    case Type::String: {
        QString escaped = text;
        escaped.replace(u'"', QStringLiteral("\"\""));
        return u'"' + escaped + u'"';
    }
    case Type::Boolean:
        return number != 0.0 ? QStringLiteral("TRUE") : QStringLiteral("FALSE");
    case Type::Error:
        return Value::errorString(error);
    case Type::OpenParen:
        return QStringLiteral("(");
    case Type::CloseParen:
        return QStringLiteral(")");
    case Type::Separator:
        return QStringLiteral(",");
    case Type::ArrayOpen:
        return QStringLiteral("{");
    case Type::ArrayClose:
        return QStringLiteral("}");
    case Type::ArrayRowSeparator:
        return QStringLiteral(";");
    case Type::Reference:
        break;
    }

    QString prefix;
    if (hasSheet) {
        prefix = CellReference::quoteSheetName(sheet) + u'!';
    }
    if (referenceError) {
        return prefix + QStringLiteral("#REF!");
    }
    switch (referenceKind) {
    case ReferenceKind::Cell:
        return prefix + columnPart(first.column, absoluteColumn1) + rowPart(first.row, absoluteRow1);
    case ReferenceKind::Range:
        return prefix + columnPart(first.column, absoluteColumn1) + rowPart(first.row, absoluteRow1) + u':' + columnPart(second.column, absoluteColumn2)
            + rowPart(second.row, absoluteRow2);
    case ReferenceKind::Columns:
        return prefix + columnPart(first.column, absoluteColumn1) + u':' + columnPart(second.column, absoluteColumn2);
    case ReferenceKind::Rows:
        return prefix + rowPart(first.row, absoluteRow1) + u':' + rowPart(second.row, absoluteRow2);
    }
    return QString();
}

namespace
{

bool isWordChar(QChar ch)
{
    return ch.isLetterOrNumber() || ch == u'_' || ch == u'.' || ch == u'$' || ch == u'\\';
}

struct RefPart {
    enum class Kind {
        Invalid,
        Cell,
        Column,
        Row,
    } kind = Kind::Invalid;
    int row = -1;
    int column = -1;
    bool absoluteRow = false;
    bool absoluteColumn = false;
};

RefPart parseRefPart(QStringView word)
{
    RefPart part;
    bool absRow = false;
    bool absCol = false;
    const CellPosition pos = CellPosition::fromString(word, &absRow, &absCol);
    if (pos.isValid()) {
        part.kind = RefPart::Kind::Cell;
        part.row = pos.row;
        part.column = pos.column;
        part.absoluteRow = absRow;
        part.absoluteColumn = absCol;
        return part;
    }
    QStringView w = word;
    bool absolute = false;
    if (w.startsWith(u'$')) {
        absolute = true;
        w = w.mid(1);
    }
    if (w.isEmpty()) {
        return part;
    }
    const int column = CellReference::columnIndex(w);
    if (column >= 0) {
        part.kind = RefPart::Kind::Column;
        part.column = column;
        part.absoluteColumn = absolute;
        return part;
    }
    bool ok = false;
    const int row = w.toInt(&ok) - 1;
    if (ok && row >= 0 && row < SheetLimits::MaxRows && w.front() != u'0') {
        part.kind = RefPart::Kind::Row;
        part.row = row;
        part.absoluteRow = absolute;
    }
    return part;
}

class Lexer
{
public:
    explicit Lexer(const QString &source)
        : m_s(source)
    {
    }

    TokenList run()
    {
        TokenList tokens;
        int arrayDepth = 0;
        while (m_i < m_s.size()) {
            const QChar ch = m_s[m_i];
            Token token;
            if (ch.isSpace()) {
                const qsizetype start = m_i;
                while (m_i < m_s.size() && m_s[m_i].isSpace()) {
                    ++m_i;
                }
                token.type = Token::Type::Whitespace;
                token.text = m_s.mid(start, m_i - start);
            } else if (ch == u'"') {
                token = lexString();
            } else if (ch == u'#') {
                token = lexError();
            } else if (ch == u'\'') {
                token = lexQuotedSheetReference();
            } else if (ch.isDigit() || (ch == u'.' && peek(1).isDigit())) {
                token = lexNumberOrRowRange();
            } else if (ch.isLetter() || ch == u'_' || ch == u'$' || ch == u'\\') {
                token = lexWord();
            } else if (ch == u'(') {
                token.type = Token::Type::OpenParen;
                ++m_i;
            } else if (ch == u')') {
                token.type = Token::Type::CloseParen;
                ++m_i;
            } else if (ch == u'{') {
                token.type = Token::Type::ArrayOpen;
                ++arrayDepth;
                ++m_i;
            } else if (ch == u'}') {
                token.type = Token::Type::ArrayClose;
                --arrayDepth;
                ++m_i;
            } else if (ch == u',') {
                token.type = Token::Type::Separator;
                ++m_i;
            } else if (ch == u';' && arrayDepth > 0) {
                token.type = Token::Type::ArrayRowSeparator;
                ++m_i;
            } else if (ch == u'<' || ch == u'>') {
                token.type = Token::Type::Operator;
                if (peek(1) == u'=' || (ch == u'<' && peek(1) == u'>')) {
                    token.text = m_s.mid(m_i, 2);
                    m_i += 2;
                } else {
                    token.text = ch;
                    ++m_i;
                }
            } else if (QStringView(u"+-*/^&=%").contains(ch)) {
                token.type = Token::Type::Operator;
                token.text = ch;
                ++m_i;
            } else {
                token.type = Token::Type::Invalid;
                token.text = ch;
                ++m_i;
            }
            tokens.append(token);
        }
        return tokens;
    }

private:
    QChar peek(qsizetype offset) const
    {
        const qsizetype pos = m_i + offset;
        return pos < m_s.size() ? m_s[pos] : QChar();
    }

    QString readWord()
    {
        const qsizetype start = m_i;
        while (m_i < m_s.size() && isWordChar(m_s[m_i])) {
            ++m_i;
        }
        return m_s.mid(start, m_i - start);
    }

    Token lexString()
    {
        Token token;
        token.type = Token::Type::String;
        ++m_i; // opening quote
        QString value;
        while (m_i < m_s.size()) {
            if (m_s[m_i] == u'"') {
                if (peek(1) == u'"') {
                    value += u'"';
                    m_i += 2;
                    continue;
                }
                ++m_i;
                token.text = value;
                return token;
            }
            value += m_s[m_i++];
        }
        // Unterminated string
        token.type = Token::Type::Invalid;
        token.text = u'"' + value;
        return token;
    }

    Token lexError()
    {
        Token token;
        static const char16_t *errors[] = {u"#NULL!", u"#DIV/0!", u"#VALUE!", u"#REF!", u"#NAME?", u"#NUM!", u"#N/A"};
        for (const char16_t *e : errors) {
            const QStringView ev(e);
            if (QStringView(m_s).mid(m_i).startsWith(ev, Qt::CaseInsensitive)) {
                token.type = Token::Type::Error;
                token.error = Value::errorFromString(ev);
                m_i += ev.size();
                return token;
            }
        }
        token.type = Token::Type::Invalid;
        token.text = QStringLiteral("#");
        ++m_i;
        return token;
    }

    Token lexQuotedSheetReference()
    {
        const qsizetype start = m_i;
        ++m_i;
        QString sheet;
        bool closed = false;
        while (m_i < m_s.size()) {
            if (m_s[m_i] == u'\'') {
                if (peek(1) == u'\'') {
                    sheet += u'\'';
                    m_i += 2;
                    continue;
                }
                ++m_i;
                closed = true;
                break;
            }
            sheet += m_s[m_i++];
        }
        if (!closed || m_i >= m_s.size() || m_s[m_i] != u'!') {
            Token token;
            token.type = Token::Type::Invalid;
            token.text = m_s.mid(start, m_i - start);
            return token;
        }
        ++m_i; // '!'
        return lexReferenceAfterSheet(sheet, start);
    }

    Token lexReferenceAfterSheet(const QString &sheet, qsizetype start)
    {
        Token token;
        if (QStringView(m_s).mid(m_i).startsWith(u"#REF!", Qt::CaseInsensitive)) {
            m_i += 5;
            token.type = Token::Type::Reference;
            token.hasSheet = true;
            token.sheet = sheet;
            token.referenceError = true;
            return token;
        }
        const QString word = readWord();
        if (!makeReference(word, token)) {
            token = Token();
            token.type = Token::Type::Invalid;
            token.text = m_s.mid(start, m_i - start);
            return token;
        }
        token.hasSheet = true;
        token.sheet = sheet;
        return token;
    }

    /// Builds a reference token from @p firstWord, consuming a ":second" part if present.
    bool makeReference(const QString &firstWord, Token &token)
    {
        const RefPart a = parseRefPart(firstWord);
        if (a.kind == RefPart::Kind::Invalid) {
            return false;
        }
        token.type = Token::Type::Reference;
        token.first = CellPosition(std::max(a.row, 0), std::max(a.column, 0));
        token.second = token.first;
        token.absoluteRow1 = token.absoluteRow2 = a.absoluteRow;
        token.absoluteColumn1 = token.absoluteColumn2 = a.absoluteColumn;

        if (m_i < m_s.size() && m_s[m_i] == u':') {
            const qsizetype save = m_i;
            ++m_i;
            // Microsoft Excel allows a repeated sheet prefix on the second half: Sheet1!A1:Sheet1!B2
            const qsizetype wordStart = m_i;
            QString secondWord = readWord();
            if (m_i < m_s.size() && m_s[m_i] == u'!') {
                ++m_i;
                secondWord = readWord();
            } else if (secondWord.isEmpty() && wordStart < m_s.size() && m_s[wordStart] == u'\'') {
                m_i = save;
                return finishSingle(a, token);
            }
            const RefPart b = parseRefPart(secondWord);
            if (a.kind == RefPart::Kind::Cell && b.kind == RefPart::Kind::Cell) {
                token.referenceKind = Token::ReferenceKind::Range;
            } else if (a.kind == RefPart::Kind::Column && b.kind == RefPart::Kind::Column) {
                token.referenceKind = Token::ReferenceKind::Columns;
            } else if (a.kind == RefPart::Kind::Row && b.kind == RefPart::Kind::Row) {
                token.referenceKind = Token::ReferenceKind::Rows;
            } else {
                m_i = save;
                return finishSingle(a, token);
            }
            token.second = CellPosition(std::max(b.row, 0), std::max(b.column, 0));
            token.absoluteRow2 = b.absoluteRow;
            token.absoluteColumn2 = b.absoluteColumn;
            return true;
        }
        return finishSingle(a, token);
    }

    bool finishSingle(const RefPart &a, Token &token)
    {
        if (a.kind != RefPart::Kind::Cell) {
            return false;
        }
        token.referenceKind = Token::ReferenceKind::Cell;
        return true;
    }

    Token lexNumberOrRowRange()
    {
        const qsizetype start = m_i;
        // Row range like 3:5 or 3:$5
        {
            qsizetype j = m_i;
            while (j < m_s.size() && m_s[j].isDigit()) {
                ++j;
            }
            if (j < m_s.size() && m_s[j] == u':' && j > m_i) {
                const qsizetype save = m_i;
                const QString word = readWord();
                Token token;
                if (makeReference(word, token)) {
                    return token;
                }
                m_i = save;
            }
        }
        while (m_i < m_s.size() && m_s[m_i].isDigit()) {
            ++m_i;
        }
        if (m_i < m_s.size() && m_s[m_i] == u'.') {
            ++m_i;
            while (m_i < m_s.size() && m_s[m_i].isDigit()) {
                ++m_i;
            }
        }
        if (m_i < m_s.size() && (m_s[m_i] == u'e' || m_s[m_i] == u'E')) {
            qsizetype j = m_i + 1;
            if (j < m_s.size() && (m_s[j] == u'+' || m_s[j] == u'-')) {
                ++j;
            }
            if (j < m_s.size() && m_s[j].isDigit()) {
                m_i = j;
                while (m_i < m_s.size() && m_s[m_i].isDigit()) {
                    ++m_i;
                }
            }
        }
        Token token;
        token.text = m_s.mid(start, m_i - start);
        bool ok = false;
        token.number = token.text.toDouble(&ok);
        token.type = ok ? Token::Type::Number : Token::Type::Invalid;
        return token;
    }

    Token lexWord()
    {
        const qsizetype start = m_i;
        const QString word = readWord();
        Token token;

        if (m_i < m_s.size() && m_s[m_i] == u'!') {
            ++m_i;
            return lexReferenceAfterSheet(word, start);
        }
        if (m_i < m_s.size() && m_s[m_i] == u'(') {
            token.type = Token::Type::Function;
            token.text = word;
            return token;
        }
        if (makeReference(word, token)) {
            return token;
        }
        token = Token();
        if (word.compare(QLatin1String("TRUE"), Qt::CaseInsensitive) == 0 || word.compare(QLatin1String("FALSE"), Qt::CaseInsensitive) == 0) {
            token.type = Token::Type::Boolean;
            token.number = word.compare(QLatin1String("TRUE"), Qt::CaseInsensitive) == 0 ? 1.0 : 0.0;
            return token;
        }
        token.type = Token::Type::Name;
        token.text = word;
        return token;
    }

    const QString &m_s;
    qsizetype m_i = 0;
};

/// Returns false if the shifted coordinate leaves the grid.
bool shift(int &value, int offset, int limit)
{
    value += offset;
    return value >= 0 && value < limit;
}

} // namespace

TokenList tokenize(const QString &formula)
{
    return Lexer(formula).run();
}

QString serialize(const TokenList &tokens)
{
    QString result;
    for (const Token &token : tokens) {
        result += token.toString();
    }
    return result;
}

QString translate(const QString &formula, int rowOffset, int columnOffset)
{
    TokenList tokens = tokenize(formula);
    for (Token &t : tokens) {
        if (t.type != Token::Type::Reference || t.referenceError) {
            continue;
        }
        bool ok = true;
        if (t.referenceKind != Token::ReferenceKind::Columns) {
            if (!t.absoluteRow1) {
                ok &= shift(t.first.row, rowOffset, SheetLimits::MaxRows);
            }
            if (!t.absoluteRow2) {
                ok &= shift(t.second.row, rowOffset, SheetLimits::MaxRows);
            }
        }
        if (t.referenceKind != Token::ReferenceKind::Rows) {
            if (!t.absoluteColumn1) {
                ok &= shift(t.first.column, columnOffset, SheetLimits::MaxColumns);
            }
            if (!t.absoluteColumn2) {
                ok &= shift(t.second.column, columnOffset, SheetLimits::MaxColumns);
            }
        }
        if (!ok) {
            t.referenceError = true;
        }
    }
    return serialize(tokens);
}

static bool refersToSheet(const Token &t, const QString &formulaSheet, const QString &targetSheet)
{
    const QString &sheet = t.hasSheet ? t.sheet : formulaSheet;
    return sheet.compare(targetSheet, Qt::CaseInsensitive) == 0;
}

QString
adjustForStructureChange(const QString &formula, const QString &formulaSheet, const QString &targetSheet, Qt::Orientation orientation, int at, int count)
{
    TokenList tokens = tokenize(formula);
    bool changed = false;
    const bool vertical = orientation == Qt::Vertical; // rows
    const int limit = vertical ? SheetLimits::MaxRows : SheetLimits::MaxColumns;

    for (Token &t : tokens) {
        if (t.type != Token::Type::Reference || t.referenceError || !refersToSheet(t, formulaSheet, targetSheet)) {
            continue;
        }
        if (vertical && t.referenceKind == Token::ReferenceKind::Columns) {
            continue;
        }
        if (!vertical && t.referenceKind == Token::ReferenceKind::Rows) {
            continue;
        }
        int &a = vertical ? t.first.row : t.first.column;
        int &b = vertical ? t.second.row : t.second.column;
        int lo = std::min(a, b);
        int hi = std::max(a, b);

        if (count > 0) {
            if (lo >= at) {
                lo += count;
            }
            if (hi >= at) {
                hi += count;
            }
            if (hi >= limit) {
                hi = limit - 1;
            }
            if (lo >= limit) {
                t.referenceError = true;
            }
        } else {
            const int removed = -count;
            const int removeEnd = at + removed - 1;
            if (lo >= at && hi <= removeEnd) {
                t.referenceError = true;
            } else {
                auto map = [&](int v, bool isLow) {
                    if (v < at) {
                        return v;
                    }
                    if (v > removeEnd) {
                        return v - removed;
                    }
                    // Inside the removed block: clamp to the block edge.
                    return isLow ? at : at - 1;
                };
                lo = map(lo, true);
                hi = map(hi, false);
            }
        }
        if (!t.referenceError) {
            a = lo;
            b = hi;
        }
        changed = true;
    }
    return changed ? serialize(tokens) : formula;
}

QString renameSheet(const QString &formula, const QString &oldName, const QString &newName)
{
    TokenList tokens = tokenize(formula);
    bool changed = false;
    for (Token &t : tokens) {
        if (t.type == Token::Type::Reference && t.hasSheet && t.sheet.compare(oldName, Qt::CaseInsensitive) == 0) {
            t.sheet = newName;
            changed = true;
        }
    }
    return changed ? serialize(tokens) : formula;
}

QString invalidateSheet(const QString &formula, const QString &sheetName)
{
    TokenList tokens = tokenize(formula);
    bool changed = false;
    for (Token &t : tokens) {
        if (t.type == Token::Type::Reference && t.hasSheet && t.sheet.compare(sheetName, Qt::CaseInsensitive) == 0) {
            t.hasSheet = false;
            t.referenceError = true;
            changed = true;
        }
    }
    return changed ? serialize(tokens) : formula;
}

} // namespace Formula
