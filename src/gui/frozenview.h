/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FROZENVIEW_H
#define FROZENVIEW_H

#include <QTableView>

class SheetView;

/**
 * One of the fixed areas of Freeze Panes: frozen rows (Top), frozen columns
 * (Left) or their intersection (Corner).
 *
 * It is a second view onto the same model, selection and delegate, laid over
 * the main grid and scrolled in step with it, so frozen cells look and behave
 * like any other cell (selection, editing, headers).
 */
class FrozenView : public QTableView
{
    Q_OBJECT

public:
    enum class Region {
        Top,
        Left,
        Corner,
    };

    FrozenView(SheetView *main, Region region);

    Region region() const
    {
        return m_region;
    }

    /// Copies section sizes, hidden sections, merges and fonts from the main view.
    void syncLayout();

    // Editing entry points used by SheetView
    bool startEdit(const QModelIndex &index, EditTrigger trigger, QEvent *event);
    void commitEditor(QWidget *editor);
    void cancelEditor(QWidget *editor);

    void scrollTo(const QModelIndex &index, ScrollHint hint = EnsureVisible) override;

protected:
    bool edit(const QModelIndex &index, EditTrigger trigger, QEvent *event) override;
    void closeEditor(QWidget *editor, QAbstractItemDelegate::EndEditHint hint) override;
    void paintEvent(QPaintEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;

private:
    SheetView *m_main;
    Region m_region;
    QSet<int> m_sizedColumns;
    QSet<int> m_sizedRows;
    QSet<int> m_hiddenColumns;
    QSet<int> m_hiddenRows;
};

#endif // FROZENVIEW_H
