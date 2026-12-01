/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "parser.h"

namespace Formula
{

QString canonicalFunctionName(const QString &name)
{
    QString upper = name.toUpper();
    static const QLatin1String prefixes[] = {
        QLatin1String("_XLFN._XLWS."),
        QLatin1String("_XLFN."),
        QLatin1String("_XLWS."),
        QLatin1String("COM.MICROSOFT."),
        QLatin1String("ORG.OPENOFFICE."),
        QLatin1String("ORG.LIBREOFFICE."),
    };
    for (const QLatin1String &prefix : prefixes) {
        if (upper.startsWith(prefix)) {
            upper.remove(0, prefix.size());
            break;
        }
    }
    return upper;
}

namespace
{

class Parser
{
public:
    explicit Parser(TokenList tokens)
    {
        // Whitespace is insignificant for evaluation (Microsoft Excel's intersection
        // operator is not supported).
        for (Token &t : tokens) {
            if (t.type != Token::Type::Whitespace) {
                m_tokens.append(std::move(t));
            }
        }
    }

    std::unique_ptr<Node> run(QString *error)
    {
        if (m_tokens.isEmpty()) {
            return fail(QStringLiteral("Empty formula"), error);
        }
        auto node = parseComparison();
        if (!m_error.isEmpty()) {
            return fail(m_error, error);
        }
        if (m_pos < m_tokens.size()) {
            return fail(QStringLiteral("Unexpected token"), error);
        }
        return node;
    }

private:
    std::unique_ptr<Node> fail(const QString &message, QString *error)
    {
        if (error) {
            *error = message;
        }
        auto node = std::make_unique<Node>();
        node->kind = Node::Kind::Invalid;
        return node;
    }

    const Token *peek() const
    {
        return m_pos < m_tokens.size() ? &m_tokens[m_pos] : nullptr;
    }

    bool peekOperator(QStringView op) const
    {
        const Token *t = peek();
        return t && t->type == Token::Type::Operator && t->text == op;
    }

    void setError(const QString &message)
    {
        if (m_error.isEmpty()) {
            m_error = message;
        }
    }

    std::unique_ptr<Node> makeBinary(const QString &op, std::unique_ptr<Node> lhs, std::unique_ptr<Node> rhs)
    {
        auto node = std::make_unique<Node>();
        node->kind = Node::Kind::Binary;
        node->text = op;
        node->children.push_back(std::move(lhs));
        node->children.push_back(std::move(rhs));
        return node;
    }

    std::unique_ptr<Node> parseComparison()
    {
        auto lhs = parseConcat();
        while (const Token *t = peek()) {
            if (t->type != Token::Type::Operator) {
                break;
            }
            const QString &op = t->text;
            if (op != u"=" && op != u"<>" && op != u"<" && op != u">" && op != u"<=" && op != u">=") {
                break;
            }
            const QString opText = op;
            ++m_pos;
            lhs = makeBinary(opText, std::move(lhs), parseConcat());
        }
        return lhs;
    }

    std::unique_ptr<Node> parseConcat()
    {
        auto lhs = parseAdditive();
        while (peekOperator(u"&")) {
            ++m_pos;
            lhs = makeBinary(QStringLiteral("&"), std::move(lhs), parseAdditive());
        }
        return lhs;
    }

    std::unique_ptr<Node> parseAdditive()
    {
        auto lhs = parseMultiplicative();
        while (peekOperator(u"+") || peekOperator(u"-")) {
            const QString op = peek()->text;
            ++m_pos;
            lhs = makeBinary(op, std::move(lhs), parseMultiplicative());
        }
        return lhs;
    }

    std::unique_ptr<Node> parseMultiplicative()
    {
        auto lhs = parsePower();
        while (peekOperator(u"*") || peekOperator(u"/")) {
            const QString op = peek()->text;
            ++m_pos;
            lhs = makeBinary(op, std::move(lhs), parsePower());
        }
        return lhs;
    }

    std::unique_ptr<Node> parsePower()
    {
        auto lhs = parseUnary();
        while (peekOperator(u"^")) {
            ++m_pos;
            lhs = makeBinary(QStringLiteral("^"), std::move(lhs), parseUnary());
        }
        return lhs;
    }

    std::unique_ptr<Node> parseUnary()
    {
        if (peekOperator(u"-")) {
            ++m_pos;
            auto node = std::make_unique<Node>();
            node->kind = Node::Kind::Negate;
            node->children.push_back(parseUnary());
            return node;
        }
        if (peekOperator(u"+")) {
            ++m_pos;
            return parseUnary();
        }
        return parsePercent();
    }

    std::unique_ptr<Node> parsePercent()
    {
        auto node = parsePrimary();
        while (peekOperator(u"%")) {
            ++m_pos;
            auto percent = std::make_unique<Node>();
            percent->kind = Node::Kind::Percent;
            percent->children.push_back(std::move(node));
            node = std::move(percent);
        }
        return node;
    }

    std::unique_ptr<Node> parsePrimary()
    {
        const Token *t = peek();
        auto node = std::make_unique<Node>();
        if (!t) {
            setError(QStringLiteral("Unexpected end of formula"));
            return node;
        }
        switch (t->type) {
        case Token::Type::Number:
            node->kind = Node::Kind::Constant;
            node->constant = Value::number(t->number);
            ++m_pos;
            return node;
        case Token::Type::String:
            node->kind = Node::Kind::Constant;
            node->constant = Value::text(t->text);
            ++m_pos;
            return node;
        case Token::Type::Boolean:
            node->kind = Node::Kind::Constant;
            node->constant = Value::boolean(t->number != 0.0);
            ++m_pos;
            return node;
        case Token::Type::Error:
            node->kind = Node::Kind::Constant;
            node->constant = Value::error(t->error);
            ++m_pos;
            return node;
        case Token::Type::Reference:
            node->kind = Node::Kind::Reference;
            node->reference = *t;
            ++m_pos;
            return node;
        case Token::Type::Name:
            node->kind = Node::Kind::Name;
            node->text = t->text.toUpper();
            ++m_pos;
            return node;
        case Token::Type::Function:
            return parseFunction();
        case Token::Type::OpenParen: {
            ++m_pos;
            auto inner = parseComparison();
            if (!peek() || peek()->type != Token::Type::CloseParen) {
                setError(QStringLiteral("Missing closing parenthesis"));
                return inner;
            }
            ++m_pos;
            return inner;
        }
        case Token::Type::ArrayOpen:
            return parseArray();
        default:
            setError(QStringLiteral("Unexpected token"));
            ++m_pos;
            return node;
        }
    }

    std::unique_ptr<Node> parseFunction()
    {
        auto node = std::make_unique<Node>();
        node->kind = Node::Kind::Function;
        node->text = canonicalFunctionName(peek()->text);
        m_pos += 2; // name and "("

        if (peek() && peek()->type == Token::Type::CloseParen) {
            ++m_pos;
            return node;
        }
        while (true) {
            const Token *t = peek();
            if (!t) {
                setError(QStringLiteral("Missing closing parenthesis"));
                return node;
            }
            if (t->type == Token::Type::Separator || t->type == Token::Type::CloseParen) {
                auto missing = std::make_unique<Node>();
                missing->kind = Node::Kind::Missing;
                node->children.push_back(std::move(missing));
            } else {
                node->children.push_back(parseComparison());
                if (!m_error.isEmpty()) {
                    return node;
                }
            }
            t = peek();
            if (t && t->type == Token::Type::Separator) {
                ++m_pos;
                continue;
            }
            if (t && t->type == Token::Type::CloseParen) {
                ++m_pos;
                return node;
            }
            setError(QStringLiteral("Expected \",\" or \")\""));
            return node;
        }
    }

    std::unique_ptr<Node> parseArray()
    {
        auto node = std::make_unique<Node>();
        node->kind = Node::Kind::Array;
        ++m_pos; // "{"
        int columns = 0;
        int currentColumns = 0;
        while (true) {
            const Token *t = peek();
            if (!t) {
                setError(QStringLiteral("Unterminated array constant"));
                return node;
            }
            bool negative = false;
            if (t->type == Token::Type::Operator && t->text == u"-") {
                negative = true;
                ++m_pos;
                t = peek();
                if (!t) {
                    setError(QStringLiteral("Unterminated array constant"));
                    return node;
                }
            }
            auto element = std::make_unique<Node>();
            element->kind = Node::Kind::Constant;
            switch (t->type) {
            case Token::Type::Number:
                element->constant = Value::number(negative ? -t->number : t->number);
                break;
            case Token::Type::String:
                element->constant = Value::text(t->text);
                break;
            case Token::Type::Boolean:
                element->constant = Value::boolean(t->number != 0.0);
                break;
            case Token::Type::Error:
                element->constant = Value::error(t->error);
                break;
            default:
                setError(QStringLiteral("Invalid array element"));
                return node;
            }
            ++m_pos;
            node->children.push_back(std::move(element));
            ++currentColumns;

            t = peek();
            if (!t) {
                setError(QStringLiteral("Unterminated array constant"));
                return node;
            }
            if (t->type == Token::Type::Separator) {
                ++m_pos;
            } else if (t->type == Token::Type::ArrayRowSeparator) {
                if (columns == 0) {
                    columns = currentColumns;
                } else if (columns != currentColumns) {
                    setError(QStringLiteral("Array rows differ in length"));
                    return node;
                }
                currentColumns = 0;
                ++m_pos;
            } else if (t->type == Token::Type::ArrayClose) {
                if (columns != 0 && columns != currentColumns) {
                    setError(QStringLiteral("Array rows differ in length"));
                    return node;
                }
                node->arrayColumns = currentColumns;
                ++m_pos;
                return node;
            } else {
                setError(QStringLiteral("Invalid array constant"));
                return node;
            }
        }
    }

    TokenList m_tokens;
    qsizetype m_pos = 0;
    QString m_error;
};

} // namespace

NodePtr parse(const QString &formula, QString *errorMessage)
{
    return Parser(tokenize(formula)).run(errorMessage);
}

} // namespace Formula
