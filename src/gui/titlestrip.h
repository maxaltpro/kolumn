/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef TITLESTRIP_H
#define TITLESTRIP_H

#include <QWidget>

class QAction;
class QHBoxLayout;
class QToolButton;

/**
 * The title strip: the row directly under the window's title bar, coloured like
 * the title bar so the two read as one, the way Microsoft Excel puts its Quick
 * Access Toolbar and Search box into its title bar. Kolumn can't draw into the
 * title bar (KWin draws it), so this is where those controls live:
 *
 * - leading: the Quick Access Toolbar (Save, Undo, Redo; AutoSave belongs here too);
 * - centre: the Search box;
 * - trailing: window-level buttons such as the Settings menu.
 *
 * The colours are the title bar's own, read from the active colour scheme the
 * way KWin's decorations read them, for the active and the inactive window.
 */
class TitleStrip : public QWidget
{
    Q_OBJECT

public:
    explicit TitleStrip(QWidget *parent = nullptr);

    /// Adds a button for @p action to the Quick Access Toolbar.
    QToolButton *addQuickAccessAction(QAction *action);
    /// Shows or hides the Quick Access Toolbar (it only applies to an open workbook).
    void setQuickAccessVisible(bool visible);

    /// Puts @p widget (the Search box) in the centre.
    void setSearchWidget(QWidget *widget);

    /// Adds an icon-only button at the trailing end.
    QToolButton *addTrailingButton();

    /// True when the title bar's text colour reads better on the title bar than the icon
    /// theme's colour, so the strip's buttons paint their icons in the title bar's text colour.
    bool recolorsIcons() const;

    /// The title bar colours of the active colour scheme.
    struct Colors {
        QColor activeBackground;
        QColor activeForeground;
        QColor inactiveBackground;
        QColor inactiveForeground;
    };
    static Colors titleBarColors();

protected:
    void changeEvent(QEvent *event) override;

private:
    void updateColors();

    QWidget *m_quickAccess;
    QHBoxLayout *m_quickAccessLayout;
    QHBoxLayout *m_centerLayout;
    QHBoxLayout *m_trailingLayout;
    bool m_recolorIcons = false;
    bool m_updatingColors = false;
};

#endif // TITLESTRIP_H
