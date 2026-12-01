/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef STATUSBAR_H
#define STATUSBAR_H

#include "core/cellreference.h"

#include <QStatusBar>

class QLabel;
class QSlider;
class QToolButton;
class Workbook;
class Sheet;

/**
 * Microsoft Excel's status bar: cell mode, circular-reference and accessibility
 * indicators, selection statistics and the zoom slider.
 */
class StatusBar : public QStatusBar
{
    Q_OBJECT

public:
    explicit StatusBar(QWidget *parent = nullptr);

    void setModeText(const QString &text);
    void updateStatistics(Workbook *workbook, Sheet *sheet, const QList<CellRange> &ranges);
    void setCircularReference(const QString &reference);
    void setAccessibilityIssues(int count);
    void setZoom(int percent);

Q_SIGNALS:
    void zoomRequested(int percent);
    void zoomDialogRequested();
    void accessibilityPaneRequested();

protected:
    void contextMenuEvent(QContextMenuEvent *event) override;

private:
    QLabel *m_mode;
    QLabel *m_circular;
    QToolButton *m_accessibility;
    QLabel *m_statistics;
    QToolButton *m_zoomOut;
    QSlider *m_zoomSlider;
    QToolButton *m_zoomIn;
    QToolButton *m_zoomLabel;
    bool m_updatingZoom = false;
    int m_zoom = 100; ///< Exact zoom; the slider position is too coarse to read it back from.

    // Last computed statistics, re-rendered when the visible set changes.
    Workbook *m_workbook = nullptr;
    Sheet *m_sheet = nullptr;
    QList<CellRange> m_ranges;
};

#endif // STATUSBAR_H
