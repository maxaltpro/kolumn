/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SORTDIALOG_H
#define SORTDIALOG_H

#include "core/workbook.h"

#include <QDialog>

class QCheckBox;
class QPushButton;
class QTableWidget;

/**
 * Microsoft Excel's Sort dialog: sort a range by several columns ("levels").
 */
class SortDialog : public QDialog
{
    Q_OBJECT

public:
    /// Microsoft Excel sorts by up to 64 columns.
    static constexpr int MaxLevels = 64;

    SortDialog(Workbook *workbook, Sheet *sheet, const CellRange &range, bool hasHeader, int firstColumn, QWidget *parent = nullptr);

    QList<Workbook::SortKey> keys() const;
    bool hasHeader() const;

private:
    void rebuild();
    void updateButtons();
    QString columnLabel(int column) const;
    QStringList orderLabels(int column) const;

    Workbook *m_workbook;
    Sheet *m_sheet;
    CellRange m_range;
    QList<Workbook::SortKey> m_levels;
    QTableWidget *m_table;
    QCheckBox *m_header;
    QPushButton *m_add;
    QPushButton *m_delete;
    QPushButton *m_copy;
    QPushButton *m_up;
    QPushButton *m_down;
};

#endif // SORTDIALOG_H
