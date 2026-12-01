/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "search.h"

#include "numberformat.h"
#include "workbook.h"

#include <QRegularExpression>

namespace Search
{

namespace
{

QRegularExpression compile(const Options &options)
{
    // Microsoft Excel wildcards: * any run, ? one character, ~ escapes.
    QString rx;
    const QString &p = options.pattern;
    for (qsizetype i = 0; i < p.size(); ++i) {
        const QChar ch = p[i];
        if (ch == u'~' && i + 1 < p.size()) {
            rx += QRegularExpression::escape(QString(p[++i]));
        } else if (ch == u'*') {
            rx += QStringLiteral(".*");
        } else if (ch == u'?') {
            rx += u'.';
        } else {
            rx += QRegularExpression::escape(QString(ch));
        }
    }
    if (options.entireCell) {
        rx = QStringLiteral("\\A(?:") + rx + QStringLiteral(")\\z");
    }
    QRegularExpression::PatternOptions flags = QRegularExpression::UseUnicodePropertiesOption;
    if (!options.matchCase) {
        flags |= QRegularExpression::CaseInsensitiveOption;
    }
    return QRegularExpression(rx, flags);
}

QString cellText(Workbook *workbook, Sheet *sheet, const CellPosition &pos, const Options &options, const QLocale &locale)
{
    const Cell *cell = sheet->cell(pos);
    if (!cell || !cell->hasContent()) {
        return QString();
    }
    if (options.inFormulas) {
        return cell->inputText();
    }
    const Value v = workbook->cellValue(sheet, pos.row, pos.column);
    return NumberFormat::format(v, workbook->format(cell->styleId).numberFormat, locale, workbook->date1904()).text;
}

QList<Sheet *> sheetsInScope(Workbook *workbook, Sheet *current, const Options &options)
{
    QList<Sheet *> sheets;
    if (!options.wholeWorkbook) {
        sheets.append(current);
        return sheets;
    }
    // Start at the current sheet, as Microsoft Excel does.
    const int start = std::max(0, workbook->indexOf(current));
    for (int i = 0; i < workbook->sheetCount(); ++i) {
        sheets.append(workbook->sheet((start + i) % workbook->sheetCount()));
    }
    return sheets;
}

QList<CellPosition> orderedPositions(Sheet *sheet, bool byColumns)
{
    QList<CellPosition> positions;
    for (auto it = sheet->cells().cbegin(); it != sheet->cells().cend(); ++it) {
        if (it.value().hasContent()) {
            positions.append(Sheet::positionFromKey(it.key()));
        }
    }
    std::sort(positions.begin(), positions.end(), [byColumns](const CellPosition &a, const CellPosition &b) {
        if (byColumns) {
            return a.column != b.column ? a.column < b.column : a.row < b.row;
        }
        return a.row != b.row ? a.row < b.row : a.column < b.column;
    });
    return positions;
}

} // namespace

bool matches(const QString &text, const Options &options)
{
    if (options.pattern.isEmpty()) {
        return false;
    }
    return compile(options).match(text).hasMatch();
}

QString replaced(const QString &text, const QString &replacement, const Options &options)
{
    if (options.entireCell) {
        return matches(text, options) ? replacement : text;
    }
    // Assemble manually so the replacement is always literal (no \1 back-references).
    QString result;
    qsizetype last = 0;
    QRegularExpressionMatchIterator it = compile(options).globalMatch(text);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        if (m.capturedLength() == 0) {
            continue;
        }
        result += QStringView(text).mid(last, m.capturedStart() - last);
        result += replacement;
        last = m.capturedEnd();
    }
    result += QStringView(text).mid(last);
    return result;
}

QList<Match> findAll(Workbook *workbook, Sheet *currentSheet, const Options &options, const QLocale &locale)
{
    QList<Match> result;
    if (options.pattern.isEmpty()) {
        return result;
    }
    const QRegularExpression rx = compile(options);
    for (Sheet *sheet : sheetsInScope(workbook, currentSheet, options)) {
        for (const CellPosition &pos : orderedPositions(sheet, options.byColumns)) {
            const QString text = cellText(workbook, sheet, pos, options, locale);
            if (rx.match(text).hasMatch()) {
                result.append({sheet, pos, text});
            }
        }
    }
    return result;
}

Match findNext(Workbook *workbook, Sheet *currentSheet, const CellPosition &from, const Options &options, bool backwards, const QLocale &locale)
{
    QList<Match> all = findAll(workbook, currentSheet, options, locale);
    if (all.isEmpty()) {
        return {nullptr, CellPosition(), QString()};
    }
    // Position of "from" in search order on the current sheet (the first sheet in scope).
    auto before = [&](const CellPosition &a, const CellPosition &b) {
        if (options.byColumns) {
            return a.column != b.column ? a.column < b.column : a.row < b.row;
        }
        return a.row != b.row ? a.row < b.row : a.column < b.column;
    };
    if (backwards) {
        for (auto it = all.crbegin(); it != all.crend(); ++it) {
            if (it->sheet == currentSheet && before(it->position, from)) {
                return *it;
            }
        }
        return all.last();
    }
    for (const Match &m : std::as_const(all)) {
        if (m.sheet != currentSheet || before(from, m.position)) {
            return m;
        }
    }
    return all.first(); // wrap around
}

} // namespace Search
