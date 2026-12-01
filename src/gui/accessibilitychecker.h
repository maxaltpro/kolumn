/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef ACCESSIBILITYCHECKER_H
#define ACCESSIBILITYCHECKER_H

#include "core/cellreference.h"

#include <QWidget>

class QListWidget;
class Sheet;
class Workbook;

/**
 * Review ▸ Check Accessibility: finds content that is hard to use with
 * assistive technology or hard to read, like Office's accessibility checker.
 */
namespace AccessibilityChecker
{
struct Issue {
    enum class Severity {
        Error,
        Warning,
        Tip,
    };
    Severity severity;
    QString title;
    QString detail;
    Sheet *sheet;
    CellRange range;
};

QList<Issue> check(Workbook *workbook);

/// WCAG 2 contrast ratio between two colours (1–21).
double contrastRatio(const QColor &a, const QColor &b);
}

/**
 * Side pane listing the issues; activating one selects the affected cells.
 */
class AccessibilityPane : public QWidget
{
    Q_OBJECT

public:
    explicit AccessibilityPane(QWidget *parent = nullptr);
    void setIssues(const QList<AccessibilityChecker::Issue> &issues);

Q_SIGNALS:
    void issueActivated(Sheet *sheet, const CellRange &range);

private:
    QListWidget *m_list;
    QList<AccessibilityChecker::Issue> m_issues;
};

#endif // ACCESSIBILITYCHECKER_H
