/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "sheetmodel.h"

#include "core/formula/evaluator.h"
#include "core/numberformat.h"
#include "core/workbook.h"

#include <QDate>
#include <QLocale>

#include <cmath>

SheetModel::SheetModel(Workbook *workbook, QObject *parent)
    : QAbstractTableModel(parent)
    , m_workbook(workbook)
{
    connect(workbook, &Workbook::cellsChanged, this, &SheetModel::onCellsChanged);
    connect(workbook, &Workbook::recalculated, this, &SheetModel::refreshAll);
}

void SheetModel::setSheet(Sheet *sheet)
{
    m_sheet = sheet;
    refreshAll();
}

void SheetModel::setShowFormulas(bool show)
{
    m_showFormulas = show;
    refreshAll();
}

void SheetModel::setDefaultFont(const QFont &font)
{
    m_defaultFont = font;
    refreshAll();
}

void SheetModel::refreshAll()
{
    // QTableView repaints the viewport for any change touching visible cells.
    Q_EMIT dataChanged(index(0, 0), index(SheetLimits::MaxRows - 1, SheetLimits::MaxColumns - 1));
}

void SheetModel::onCellsChanged(Sheet *sheet, const CellRange &range)
{
    if (sheet == m_sheet && range.isValid()) {
        Q_EMIT dataChanged(index(range.top, range.left), index(range.bottom, range.right));
    }
}

int SheetModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : SheetLimits::MaxRows;
}

int SheetModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : SheetLimits::MaxColumns;
}

QFont SheetModel::cellFont(int row, int column) const
{
    const CellFormat &f = m_workbook->cellFormat(m_sheet, row, column);
    QFont font = m_defaultFont;
    if (!f.fontFamily.isEmpty()) {
        font.setFamily(f.fontFamily);
    }
    if (f.fontSize > 0) {
        font.setPointSizeF(f.fontSize);
    }
    font.setBold(f.bold);
    font.setItalic(f.italic);
    font.setUnderline(f.underline != CellFormat::Underline::None);
    font.setStrikeOut(f.strikeOut);
    return font;
}

QString SheetModel::editText(int row, int column) const
{
    if (!m_sheet) {
        return QString();
    }
    const Cell *cell = m_sheet->cell(row, column);
    if (!cell) {
        return QString();
    }
    if (cell->hasFormula()) {
        return u'=' + cell->formula;
    }
    const Value &v = cell->value;
    if (v.isNumber()) {
        const QString code = m_workbook->format(cell->styleId).numberFormat;
        const QLocale locale;
        switch (NumberFormat::category(code)) {
        case NumberFormat::Category::Date: {
            // Like Microsoft Excel: the locale's short date (with a four-digit year), plus the time if any.
            QString code = NumberFormat::shortDateCode(locale);
            if (v.asNumber() != std::floor(v.asNumber())) {
                code += QStringLiteral(" h:mm:ss");
            }
            return NumberFormat::format(v, code, locale, m_workbook->date1904()).text;
        }
        case NumberFormat::Category::Time:
            return NumberFormat::format(v, QStringLiteral("h:mm:ss"), locale, m_workbook->date1904()).text;
        case NumberFormat::Category::Percentage:
            return locale.toString(v.asNumber() * 100.0, 'g', 15) + u'%';
        default:
            return locale.toString(v.asNumber(), 'g', 15).remove(locale.groupSeparator());
        }
    }
    if (v.isText()) {
        // Text that would otherwise be parsed as a number keeps Microsoft Excel's apostrophe prefix.
        const QString &t = v.asText();
        bool numeric = false;
        QLocale().toDouble(t, &numeric);
        if (numeric || t.startsWith(u'=') || t.startsWith(u'\'')) {
            return u'\'' + t;
        }
        return t;
    }
    return v.toText();
}

QVariant SheetModel::data(const QModelIndex &index, int role) const
{
    if (!m_sheet || !index.isValid()) {
        return QVariant();
    }
    const int row = index.row();
    const int column = index.column();

    switch (role) {
    case Qt::DisplayRole: {
        const Cell *cell = m_sheet->cell(row, column);
        if (!cell) {
            return QVariant();
        }
        if (m_showFormulas && cell->hasFormula()) {
            return QString(u'=' + cell->formula);
        }
        const CellFormat &f = m_workbook->format(cell->styleId);
        if (f.hidden && cell->hasFormula() && m_showFormulas) {
            return QVariant();
        }
        return NumberFormat::format(cell->value, f.numberFormat, QLocale(), m_workbook->date1904()).text;
    }
    case Qt::EditRole:
        return editText(row, column);
    case Qt::AccessibleTextRole: {
        // Screen readers get the cell reference and the displayed value.
        const QString shown = data(index, Qt::DisplayRole).toString();
        return QStringLiteral("%1 %2").arg(CellPosition(row, column).toString(), shown);
    }
    case Qt::ForegroundRole: {
        const Cell *cell = m_sheet->cell(row, column);
        if (!cell) {
            return QVariant();
        }
        const CellFormat &f = m_workbook->format(cell->styleId);
        const NumberFormat::Result r = NumberFormat::format(cell->value, f.numberFormat, QLocale(), m_workbook->date1904());
        if (r.color.isValid()) {
            return r.color;
        }
        return f.textColor.isValid() ? QVariant(f.textColor) : QVariant();
    }
    case CellFormatRole:
        return QVariant::fromValue(quintptr(&m_workbook->cellFormat(m_sheet, row, column)));
    case ValueTypeRole: {
        const Cell *cell = m_sheet->cell(row, column);
        if (m_showFormulas && cell && cell->hasFormula()) {
            return int(Value::Type::Text);
        }
        return cell ? int(cell->value.type()) : int(Value::Type::Empty);
    }
    case FormulaRole: {
        const Cell *cell = m_sheet->cell(row, column);
        return cell && cell->hasFormula();
    }
    default:
        return QVariant();
    }
}

bool SheetModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
    if (!m_sheet || !index.isValid() || role != Qt::EditRole) {
        return false;
    }
    m_workbook->setCellInput(m_sheet, index.row(), index.column(), value.toString());
    return true;
}

QVariant SheetModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (role == Qt::DisplayRole) {
        return orientation == Qt::Horizontal ? CellReference::columnName(section) : QString::number(section + 1);
    }
    if (role == Qt::TextAlignmentRole) {
        return int(Qt::AlignCenter);
    }
    return QVariant();
}

Qt::ItemFlags SheetModel::flags(const QModelIndex &index) const
{
    if (!index.isValid()) {
        return Qt::NoItemFlags;
    }
    return Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsEditable;
}
