/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef INSERTFUNCTIONDIALOG_H
#define INSERTFUNCTIONDIALOG_H

#include <QDialog>

class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;

/**
 * Insert Function (Shift+F3): search or browse functions by category.
 */
class InsertFunctionDialog : public QDialog
{
    Q_OBJECT

public:
    explicit InsertFunctionDialog(QWidget *parent = nullptr);

    /// Pre-selects a category by its FunctionInfo::Category value, or -1 for all.
    void setCategory(int category);
    QString selectedFunction() const;

    static QString categoryName(int category);

private:
    void refill();

    QLineEdit *m_search;
    QComboBox *m_category;
    QListWidget *m_list;
    QLabel *m_syntax;
    QLabel *m_description;
};

#endif // INSERTFUNCTIONDIALOG_H
