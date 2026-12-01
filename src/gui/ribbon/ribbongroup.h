/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef RIBBONGROUP_H
#define RIBBONGROUP_H

#include <QPointer>
#include <QWidget>

class QAction;
class QFrame;
class QGridLayout;
class QLabel;
class QMenu;
class QToolButton;

/**
 * A titled group of controls on a ribbon page ("Clipboard", "Font", …).
 *
 * Content is laid out on a three-row grid; large buttons span all rows.
 * An optional dialog launcher (the small arrow in the bottom-right corner)
 * opens the group's full dialog, like in Office.
 *
 * When the window is too narrow, the ribbon collapses groups into a single
 * button that shows the group's content in a popup, as Office does.
 */
class RibbonGroup : public QWidget
{
    Q_OBJECT

public:
    explicit RibbonGroup(const QString &title, QWidget *parent = nullptr);

    /// A large button: 32 px icon, text below, optional drop-down.
    QToolButton *addLargeButton(QAction *action, QMenu *menu = nullptr, bool splitButton = false);

    /// A column of up to three small buttons with text beside the icon.
    QList<QToolButton *> addSmallColumn(const QList<QAction *> &actions);

    /// A horizontal row of widgets occupying one grid row at the given column.
    void addRow(int row, int column, const QList<QWidget *> &widgets, int columnSpan = 1);

    /// Adds a widget at the given grid position.
    void addWidget(QWidget *widget, int row, int column, int rowSpan = 1, int columnSpan = 1);

    /// Next free grid column.
    int nextColumn() const;

    void setDialogLauncher(QAction *action);

    QString title() const
    {
        return m_title;
    }

    bool isCollapsed() const
    {
        return m_collapsed;
    }
    void setCollapsed(bool collapsed);
    /// Closes the popup of a collapsed group, if open.
    void closePopup();

    // Helpers for building compact rows
    static QToolButton *smallButton(QAction *action, bool showText = false, QMenu *menu = nullptr, bool splitButton = false);

protected:
    void paintEvent(QPaintEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void showPopup();
    QIcon representativeIcon() const;

    QString m_title;
    QWidget *m_content;
    QGridLayout *m_grid;
    QLabel *m_titleLabel;
    QWidget *m_titleStrip;
    QToolButton *m_launcher = nullptr;
    QToolButton *m_collapsedButton;
    QPointer<QFrame> m_popup;
    bool m_collapsed = false;
};

#endif // RIBBONGROUP_H
