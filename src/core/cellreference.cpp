/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cellreference.h"

#include <algorithm>

QString CellReference::columnName(int column)
{
    QString name;
    int n = column + 1;
    while (n > 0) {
        const int remainder = (n - 1) % 26;
        name.prepend(QChar(u'A' + remainder));
        n = (n - 1) / 26;
    }
    return name;
}

int CellReference::columnIndex(QStringView name)
{
    if (name.isEmpty() || name.size() > 3) {
        return -1;
    }
    int result = 0;
    for (const QChar ch : name) {
        const char16_t upper = ch.toUpper().unicode();
        if (upper < u'A' || upper > u'Z') {
            return -1;
        }
        result = result * 26 + (upper - u'A' + 1);
    }
    result -= 1;
    return result < SheetLimits::MaxColumns ? result : -1;
}

QString CellReference::quoteSheetName(const QString &name)
{
    bool needsQuotes = name.isEmpty() || name.front().isDigit();
    for (const QChar ch : name) {
        if (!ch.isLetterOrNumber() && ch != u'_' && ch != u'.') {
            needsQuotes = true;
            break;
        }
    }
    // A name that looks like a cell reference ("A1", "R1C1") must be quoted too.
    if (!needsQuotes && CellPosition::fromString(name).isValid()) {
        needsQuotes = true;
    }
    if (!needsQuotes) {
        return name;
    }
    QString escaped = name;
    escaped.replace(u'\'', QStringLiteral("''"));
    return u'\'' + escaped + u'\'';
}

QString CellPosition::toString() const
{
    return CellReference::columnName(column) + QString::number(row + 1);
}

CellPosition CellPosition::fromString(QStringView text, bool *absoluteRow, bool *absoluteColumn)
{
    qsizetype i = 0;
    bool absCol = false;
    bool absRow = false;
    if (i < text.size() && text[i] == u'$') {
        absCol = true;
        ++i;
    }
    const qsizetype letterStart = i;
    while (i < text.size() && text[i].isLetter() && text[i].unicode() < 128) {
        ++i;
    }
    const int column = CellReference::columnIndex(text.mid(letterStart, i - letterStart));
    if (column < 0) {
        return {};
    }
    if (i < text.size() && text[i] == u'$') {
        absRow = true;
        ++i;
    }
    const qsizetype digitStart = i;
    while (i < text.size() && text[i].isDigit()) {
        ++i;
    }
    if (i != text.size() || digitStart == i || text[digitStart] == u'0') {
        return {};
    }
    bool ok = false;
    const int row = text.mid(digitStart).toInt(&ok) - 1;
    if (!ok || row < 0 || row >= SheetLimits::MaxRows) {
        return {};
    }
    if (absoluteRow) {
        *absoluteRow = absRow;
    }
    if (absoluteColumn) {
        *absoluteColumn = absCol;
    }
    return {row, column};
}

CellRange CellRange::intersected(const CellRange &other) const
{
    CellRange r(std::max(top, other.top), std::max(left, other.left), std::min(bottom, other.bottom), std::min(right, other.right));
    return r.isValid() ? r : CellRange();
}

CellRange CellRange::united(const CellRange &other) const
{
    if (!isValid()) {
        return other;
    }
    if (!other.isValid()) {
        return *this;
    }
    return {std::min(top, other.top), std::min(left, other.left), std::max(bottom, other.bottom), std::max(right, other.right)};
}

QString CellRange::toString() const
{
    if (!isValid()) {
        return QString();
    }
    if (top == 0 && bottom == SheetLimits::MaxRows - 1) {
        return CellReference::columnName(left) + u':' + CellReference::columnName(right);
    }
    if (left == 0 && right == SheetLimits::MaxColumns - 1) {
        return QString::number(top + 1) + u':' + QString::number(bottom + 1);
    }
    if (isSingleCell()) {
        return topLeft().toString();
    }
    return topLeft().toString() + u':' + CellPosition(bottom, right).toString();
}

static QString stripDollars(QStringView text)
{
    QString s = text.toString();
    s.remove(u'$');
    return s;
}

CellRange CellRange::fromString(QStringView text)
{
    const qsizetype colon = text.indexOf(u':');
    if (colon < 0) {
        const CellPosition pos = CellPosition::fromString(text);
        return pos.isValid() ? CellRange(pos) : CellRange();
    }
    const QString first = stripDollars(text.left(colon));
    const QString second = stripDollars(text.mid(colon + 1));

    const CellPosition a = CellPosition::fromString(first);
    const CellPosition b = CellPosition::fromString(second);
    if (a.isValid() && b.isValid()) {
        return {std::min(a.row, b.row), std::min(a.column, b.column), std::max(a.row, b.row), std::max(a.column, b.column)};
    }

    // Whole columns: "A:C"
    const int colA = CellReference::columnIndex(first);
    const int colB = CellReference::columnIndex(second);
    if (colA >= 0 && colB >= 0) {
        return {0, std::min(colA, colB), SheetLimits::MaxRows - 1, std::max(colA, colB)};
    }

    // Whole rows: "3:5"
    bool okA = false;
    bool okB = false;
    const int rowA = first.toInt(&okA) - 1;
    const int rowB = second.toInt(&okB) - 1;
    if (okA && okB && rowA >= 0 && rowB >= 0 && rowA < SheetLimits::MaxRows && rowB < SheetLimits::MaxRows) {
        return {std::min(rowA, rowB), 0, std::max(rowA, rowB), SheetLimits::MaxColumns - 1};
    }
    return {};
}
