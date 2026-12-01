/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "formulaconverter.h"

#include "core/formula/evaluator.h"
#include "core/formula/tokenizer.h"

#include <QHash>

namespace FormulaConverter
{

using Formula::Token;

static QString canonicalize(const QString &formula)
{
    Formula::TokenList tokens = Formula::tokenize(formula);
    for (Token &t : tokens) {
        if (t.type == Token::Type::Function) {
            t.text = Formula::canonicalFunctionName(t.text);
        }
    }
    return Formula::serialize(tokens);
}

QString fromOoxml(const QString &formula)
{
    return canonicalize(formula);
}

QString toOoxml(const QString &formula)
{
    Formula::TokenList tokens = Formula::tokenize(formula);
    for (Token &t : tokens) {
        if (t.type == Token::Type::Function) {
            const QString name = t.text.toUpper();
            if (Formula::isFutureFunction(name)) {
                t.text = QStringLiteral("_xlfn.") + name;
            }
        }
    }
    return Formula::serialize(tokens);
}

// ---- OpenFormula ----

/// Functions LibreOffice stores with an application namespace.
static const QHash<QString, QString> &odfFunctionNames()
{
    static const QHash<QString, QString> names = [] {
        QHash<QString, QString> h;
        const char *microsoft[] = {
            "CONCAT",
            "TEXTJOIN",
            "IFS",
            "SWITCH",
            "MAXIFS",
            "MINIFS",
            "XLOOKUP",
            "CEILING.MATH",
            "FLOOR.MATH",
            "STDEV.S",
            "STDEV.P",
            "VAR.S",
            "VAR.P",
            "MODE.SNGL",
            "RANK.EQ",
        };
        for (const char *name : microsoft) {
            h.insert(QString::fromLatin1(name), QStringLiteral("COM.MICROSOFT.") + QString::fromLatin1(name));
        }
        return h;
    }();
    return names;
}

/// Converts the inside of an ODF bracketed reference ("Sheet1.A1:.B2") to Microsoft Excel syntax.
static QString convertOdfReference(const QString &inner)
{
    // Split on ':' outside quotes.
    QStringList parts;
    QString current;
    bool inQuotes = false;
    for (qsizetype i = 0; i < inner.size(); ++i) {
        const QChar ch = inner[i];
        if (ch == u'\'') {
            if (inQuotes && i + 1 < inner.size() && inner[i + 1] == u'\'') {
                current += QStringLiteral("''");
                ++i;
                continue;
            }
            inQuotes = !inQuotes;
        }
        if (ch == u':' && !inQuotes) {
            parts.append(current);
            current.clear();
            continue;
        }
        current += ch;
    }
    parts.append(current);

    QString sheet;
    QStringList cells;
    for (const QString &part : std::as_const(parts)) {
        QString p = part;
        if (p.startsWith(u'$')) {
            p.remove(0, 1);
        }
        QString partSheet;
        qsizetype dot = -1;
        if (p.startsWith(u'\'')) {
            qsizetype i = 1;
            while (i < p.size()) {
                if (p[i] == u'\'') {
                    if (i + 1 < p.size() && p[i + 1] == u'\'') {
                        partSheet += u'\'';
                        i += 2;
                        continue;
                    }
                    break;
                }
                partSheet += p[i++];
            }
            dot = p.indexOf(u'.', i);
        } else {
            dot = p.lastIndexOf(u'.');
            partSheet = dot > 0 ? p.left(dot) : QString();
        }
        if (sheet.isEmpty() && !partSheet.isEmpty()) {
            sheet = partSheet;
        }
        cells.append(dot >= 0 ? p.mid(dot + 1) : p);
    }

    for (QString &c : cells) {
        if (c.contains(QLatin1String("#REF!"), Qt::CaseInsensitive)) {
            return QStringLiteral("#REF!");
        }
    }

    // Whole column/row ranges written as explicit full-height ranges are fine as-is.
    QString result;
    if (!sheet.isEmpty()) {
        result = CellReference::quoteSheetName(sheet) + u'!';
    }
    result += cells.join(u':');
    return result;
}

/// ODF spells whole columns/rows out ("$A$1:$B$1048576"); turn them back into "$A:$B" / "$2:$2".
static QString collapseWholeLines(const QString &formula)
{
    Formula::TokenList tokens = Formula::tokenize(formula);
    bool changed = false;
    for (Token &t : tokens) {
        if (t.type != Token::Type::Reference || t.referenceKind != Token::ReferenceKind::Range || t.referenceError) {
            continue;
        }
        const bool allRows = t.first.row == 0 && t.second.row == SheetLimits::MaxRows - 1 && t.absoluteRow1 && t.absoluteRow2;
        const bool allColumns = t.first.column == 0 && t.second.column == SheetLimits::MaxColumns - 1 && t.absoluteColumn1 && t.absoluteColumn2;
        if (allRows && !allColumns) {
            t.referenceKind = Token::ReferenceKind::Columns;
            changed = true;
        } else if (allColumns && !allRows) {
            t.referenceKind = Token::ReferenceKind::Rows;
            changed = true;
        }
    }
    // ODF writes the booleans as functions: TRUE() / FALSE() → TRUE / FALSE.
    for (qsizetype i = 0; i + 2 < tokens.size(); ++i) {
        Token &t = tokens[i];
        if (t.type == Token::Type::Function
            && (t.text.compare(QLatin1String("TRUE"), Qt::CaseInsensitive) == 0 || t.text.compare(QLatin1String("FALSE"), Qt::CaseInsensitive) == 0)
            && tokens[i + 1].type == Token::Type::OpenParen && tokens[i + 2].type == Token::Type::CloseParen) {
            t.type = Token::Type::Boolean;
            t.number = t.text.compare(QLatin1String("TRUE"), Qt::CaseInsensitive) == 0 ? 1.0 : 0.0;
            tokens.remove(i + 1, 2);
            changed = true;
        }
    }
    return changed ? Formula::serialize(tokens) : formula;
}

QString fromOpenFormula(const QString &formula)
{
    QString f = formula;
    const qsizetype colon = f.indexOf(u':');
    if (colon > 0 && colon < 6 && !f.left(colon).contains(u'[') && f.left(colon).toLower() == f.left(colon)) {
        f = f.mid(colon + 1); // "of:"
    }
    if (f.startsWith(u'=')) {
        f.remove(0, 1);
    }

    QString out;
    int arrayDepth = 0;
    for (qsizetype i = 0; i < f.size(); ++i) {
        const QChar ch = f[i];
        if (ch == u'"') {
            const qsizetype start = i++;
            while (i < f.size()) {
                if (f[i] == u'"') {
                    if (i + 1 < f.size() && f[i + 1] == u'"') {
                        i += 2;
                        continue;
                    }
                    break;
                }
                ++i;
            }
            out += f.mid(start, i - start + 1);
        } else if (ch == u'[') {
            qsizetype end = i + 1;
            bool inQuotes = false;
            while (end < f.size() && (inQuotes || f[end] != u']')) {
                if (f[end] == u'\'') {
                    inQuotes = !inQuotes;
                }
                ++end;
            }
            out += convertOdfReference(f.mid(i + 1, end - i - 1));
            i = end;
        } else if (ch == u'{') {
            ++arrayDepth;
            out += ch;
        } else if (ch == u'}') {
            --arrayDepth;
            out += ch;
        } else if (ch == u';') {
            out += u',';
        } else if (ch == u'|' && arrayDepth > 0) {
            out += u';';
        } else if (ch == u'~') {
            out += u','; // union operator; not evaluated
        } else {
            out += ch;
        }
    }
    return collapseWholeLines(canonicalize(out));
}

QString toOpenFormula(const QString &formula)
{
    Formula::TokenList tokens = Formula::tokenize(formula);
    QString out = QStringLiteral("of:=");
    int arrayDepth = 0;
    for (const Token &t : std::as_const(tokens)) {
        switch (t.type) {
        case Token::Type::Reference: {
            QString sheetPart;
            if (t.hasSheet) {
                QString name = t.sheet;
                const bool needsQuotes = CellReference::quoteSheetName(name) != name || name.contains(u'.');
                if (needsQuotes) {
                    name.replace(u'\'', QStringLiteral("''"));
                    name = u'\'' + name + u'\'';
                }
                sheetPart = u'$' + name;
            }
            if (t.referenceError) {
                out += u'[' + sheetPart + QStringLiteral(".#REF!]");
                break;
            }
            auto cell = [](int row, int column, bool absRow, bool absCol) {
                return (absCol ? QStringLiteral("$") : QString()) + CellReference::columnName(column) + (absRow ? QStringLiteral("$") : QString())
                    + QString::number(row + 1);
            };
            switch (t.referenceKind) {
            case Token::ReferenceKind::Cell:
                out += u'[' + sheetPart + u'.' + cell(t.first.row, t.first.column, t.absoluteRow1, t.absoluteColumn1) + u']';
                break;
            case Token::ReferenceKind::Range:
                out += u'[' + sheetPart + u'.' + cell(t.first.row, t.first.column, t.absoluteRow1, t.absoluteColumn1) + QStringLiteral(":.")
                    + cell(t.second.row, t.second.column, t.absoluteRow2, t.absoluteColumn2) + u']';
                break;
            case Token::ReferenceKind::Columns:
                out += u'[' + sheetPart + u'.' + cell(0, t.first.column, true, t.absoluteColumn1) + QStringLiteral(":.")
                    + cell(SheetLimits::MaxRows - 1, t.second.column, true, t.absoluteColumn2) + u']';
                break;
            case Token::ReferenceKind::Rows:
                out += u'[' + sheetPart + u'.' + cell(t.first.row, 0, t.absoluteRow1, true) + QStringLiteral(":.")
                    + cell(t.second.row, SheetLimits::MaxColumns - 1, t.absoluteRow2, true) + u']';
                break;
            }
            break;
        }
        case Token::Type::Function: {
            const QString name = t.text.toUpper();
            out += odfFunctionNames().value(name, name);
            break;
        }
        case Token::Type::Boolean:
            out += t.number != 0.0 ? QStringLiteral("TRUE()") : QStringLiteral("FALSE()");
            break;
        case Token::Type::Separator:
            out += u';';
            break;
        case Token::Type::ArrayOpen:
            ++arrayDepth;
            out += u'{';
            break;
        case Token::Type::ArrayClose:
            --arrayDepth;
            out += u'}';
            break;
        case Token::Type::ArrayRowSeparator:
            out += u'|';
            break;
        default:
            out += t.toString();
            break;
        }
    }
    return out;
}

} // namespace FormulaConverter
