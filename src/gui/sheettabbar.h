/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SHEETTABBAR_H
#define SHEETTABBAR_H

#include <QTabBar>
#include <QWidget>

class QToolButton;
class Workbook;
class Sheet;

/**
 * Tab bar showing the sheet tabs with their tab colours (Microsoft Excel draws the
 * colour as an underline on the tab).
 */
class SheetTabs : public QTabBar
{
    Q_OBJECT

public:
    using QTabBar::QTabBar;

    /// No wider than the tabs themselves: QTabBar's minimum reserves room for its scroll
    /// buttons, which made a single sheet take the space of about two.
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
};

/**
 * The sheet navigation area left of the horizontal scroll bar:
 * scroll buttons, sheet tabs and the "New sheet" (+) button.
 */
class SheetTabBar : public QWidget
{
    Q_OBJECT

public:
    explicit SheetTabBar(QWidget *parent = nullptr);

    void setWorkbook(Workbook *workbook);
    /// Rebuilds the tabs from the workbook's sheets (hidden sheets are skipped).
    void rebuild();
    void setCurrentSheet(Sheet *sheet);
    Sheet *sheetAt(int tabIndex) const;

Q_SIGNALS:
    void sheetActivated(Sheet *sheet);
    void addSheetRequested();
    void renameRequested(Sheet *sheet);
    void contextMenuRequested(Sheet *sheet, const QPoint &globalPos);
    void sheetMoved(Sheet *sheet, int newWorkbookIndex);

private:
    SheetTabs *m_tabs;
    QToolButton *m_add;
    Workbook *m_workbook = nullptr;
    QList<Sheet *> m_tabSheets;
    bool m_rebuilding = false;
};

#endif // SHEETTABBAR_H
