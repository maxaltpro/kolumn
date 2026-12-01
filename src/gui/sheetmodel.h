/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef SHEETMODEL_H
#define SHEETMODEL_H

#include "core/cellreference.h"

#include <QAbstractTableModel>
#include <QFont>

class Sheet;
class Workbook;

/**
 * Exposes one sheet of a workbook to Qt's item views.
 *
 * The model always has the full grid size (1 048 576 × 16 384); storage is
 * sparse, and QTableView only queries the visible cells.
 */
class SheetModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    enum Roles {
        CellFormatRole = Qt::UserRole + 1, ///< const CellFormat * as quintptr
        ValueTypeRole, ///< int(Value::Type)
        FormulaRole, ///< bool: cell holds a formula
    };

    explicit SheetModel(Workbook *workbook, QObject *parent = nullptr);

    void setSheet(Sheet *sheet);
    Sheet *sheet() const
    {
        return m_sheet;
    }
    Workbook *workbook() const
    {
        return m_workbook;
    }

    /// Show formulas instead of their results (Formulas ▸ Show Formulas, Ctrl+`).
    void setShowFormulas(bool show);
    bool showFormulas() const
    {
        return m_showFormulas;
    }

    /// The font used for cells without an explicit font.
    void setDefaultFont(const QFont &font);
    QFont defaultFont() const
    {
        return m_defaultFont;
    }
    /// Effective font of a cell (at 100 % zoom).
    QFont cellFont(int row, int column) const;

    /// Text for editing: the formula, or the value in the user's locale.
    QString editText(int row, int column) const;

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    bool setData(const QModelIndex &index, const QVariant &value, int role = Qt::EditRole) override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;

    void refreshAll();

private:
    void onCellsChanged(Sheet *sheet, const CellRange &range);

    Workbook *m_workbook;
    Sheet *m_sheet = nullptr;
    QFont m_defaultFont;
    bool m_showFormulas = false;
};

#endif // SHEETMODEL_H
