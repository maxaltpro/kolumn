/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CELLDELEGATE_H
#define CELLDELEGATE_H

#include <QLineEdit>
#include <QStyledItemDelegate>

class SheetView;

/**
 * The in-cell editor. Implements Microsoft Excel's two editing modes:
 * "Enter" mode (typing started by a key press: arrow keys commit and move)
 * and "Edit" mode (F2 or double-click: arrow keys move the caret).
 */
class CellEditor : public QLineEdit
{
    Q_OBJECT

public:
    enum class Move {
        None,
        Down,
        Up,
        Right,
        Left,
        FillSelection, ///< Ctrl+Enter
    };

    explicit CellEditor(QWidget *parent = nullptr);

    bool isEnterMode() const
    {
        return m_enterMode;
    }
    void setEnterMode(bool enter)
    {
        m_enterMode = enter;
    }

Q_SIGNALS:
    void commitRequested(CellEditor::Move move);
    void cancelRequested();

protected:
    bool event(QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    bool m_enterMode = true;
};

/**
 * Paints cells through CellPainter and creates CellEditors.
 */
class CellDelegate : public QStyledItemDelegate
{
    Q_OBJECT

public:
    explicit CellDelegate(SheetView *view);

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;

    /// Where a filter header cell with rectangle @p cell has its drop-down button.
    QRect filterButtonRect(const QRect &cell) const;
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;

    QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    void setEditorData(QWidget *editor, const QModelIndex &index) const override;
    void setModelData(QWidget *editor, QAbstractItemModel *model, const QModelIndex &index) const override;
    void updateEditorGeometry(QWidget *editor, const QStyleOptionViewItem &option, const QModelIndex &index) const override;

    /// Whether the next editor starts empty (typing replaces the content).
    void setReplaceContent(bool replace)
    {
        m_replace = replace;
    }
    bool replaceContent() const
    {
        return m_replace;
    }

protected:
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    void paintCell(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const;
    SheetView *m_view;
    bool m_replace = false;
};

#endif // CELLDELEGATE_H
