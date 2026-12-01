/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef FORMULABAR_H
#define FORMULABAR_H

#include <QWidget>

class QComboBox;
class QLineEdit;
class QToolButton;
class QAction;

/**
 * The bar below the ribbon: Name Box, Cancel / Enter / Insert Function
 * buttons and the formula editor.
 */
class FormulaBar : public QWidget
{
    Q_OBJECT

public:
    explicit FormulaBar(QAction *insertFunctionAction, QWidget *parent = nullptr);

    void setReference(const QString &reference);
    void setContent(const QString &text);
    QString content() const;
    QLineEdit *editor() const
    {
        return m_editor;
    }
    bool isEditing() const
    {
        return m_editing;
    }
    /// Mirrors the in-cell editor's text without starting a formula-bar edit.
    void mirror(const QString &text);
    void setEditingButtonsEnabled(bool enabled);

    /// Focuses the Name Box (F5 / Ctrl+G "Go To").
    void focusNameBox();

Q_SIGNALS:
    /// The user typed a reference or range into the Name Box.
    void goToRequested(const QString &reference);
    void committed(const QString &text);
    void cancelled();
    void editingStarted();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QComboBox *m_nameBox;
    QToolButton *m_cancel;
    QToolButton *m_enter;
    QToolButton *m_function;
    QLineEdit *m_editor;
    QString m_original;
    bool m_editing = false;
};

#endif // FORMULABAR_H
