/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef RIBBON_H
#define RIBBON_H

#include <QFrame>

class QHBoxLayout;
class QStackedWidget;
class QTabBar;
class QToolButton;
class RibbonGroup;

/**
 * One page (tab) of the ribbon: a horizontal row of groups.
 */
class RibbonPage : public QWidget
{
    Q_OBJECT

public:
    explicit RibbonPage(QWidget *parent = nullptr);
    RibbonGroup *addGroup(const QString &title);
    QList<RibbonGroup *> groups() const
    {
        return m_groups;
    }

private:
    QHBoxLayout *m_layout;
    QList<RibbonGroup *> m_groups;
};

/**
 * The Office-style ribbon: a File button, a row of tabs and a stack of pages.
 *
 * The tab labels carry mnemonics matching Excel's key tips (Alt+H Home,
 * Alt+N Insert, Alt+P Page Layout, Alt+M Formulas, Alt+A Data, Alt+R Review,
 * Alt+W View). The ribbon can be collapsed to its tabs (Ctrl+F1 or double-
 * clicking a tab); a collapsed ribbon shows a page temporarily when a tab is
 * clicked.
 */
class Ribbon : public QFrame
{
    Q_OBJECT

public:
    explicit Ribbon(QWidget *parent = nullptr);

    RibbonPage *addPage(const QString &title);
    void setCurrentPage(int index);
    int currentPage() const;

    bool isCollapsed() const
    {
        return m_collapsed;
    }
    void setCollapsed(bool collapsed);

    /// Widgets placed at the right end of the tab row (e.g. a search field).
    void setCornerWidget(QWidget *widget);

    /// Fixes the ribbon height to fit the tallest page; call after all pages are filled.
    void updateHeight();

    /// The button that opens the File (backstage) view.
    QToolButton *fileButton() const
    {
        return m_fileButton;
    }

public Q_SLOTS:
    /// Hides a page shown temporarily over a collapsed ribbon (call after an action is triggered).
    void dismissTemporaryPage();

Q_SIGNALS:
    void fileButtonClicked();
    void collapsedChanged(bool collapsed);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    void updateFileButtonPalette();
    void showTemporarily();
    /// Collapses groups from the right until the current page fits, like Office.
    void adaptToWidth();

    QToolButton *m_fileButton;
    QTabBar *m_tabs;
    QStackedWidget *m_pages;
    QToolButton *m_collapseButton;
    QHBoxLayout *m_tabRow;
    QList<RibbonPage *> m_pageList;
    bool m_collapsed = false;
    bool m_temporarilyShown = false;
};

#endif // RIBBON_H
