/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "accessibilitychecker.h"

#include "core/workbook.h"

#include <KLocalizedString>

#include <QLabel>
#include <QListWidget>
#include <QRegularExpression>
#include <QVBoxLayout>

#include <cmath>

namespace AccessibilityChecker
{

static double luminance(const QColor &c)
{
    auto channel = [](double v) {
        v /= 255.0;
        return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * channel(c.red()) + 0.7152 * channel(c.green()) + 0.0722 * channel(c.blue());
}

double contrastRatio(const QColor &a, const QColor &b)
{
    const double la = luminance(a);
    const double lb = luminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

QList<Issue> check(Workbook *workbook)
{
    QList<Issue> issues;
    static const QRegularExpression defaultName(
        QStringLiteral("^(Sheet|%1)\\d+$").arg(QRegularExpression::escape(i18nc("@item default worksheet name stem, followed by a number", "Sheet"))));
    for (int i = 0; i < workbook->sheetCount(); ++i) {
        Sheet *sheet = workbook->sheet(i);
        if (defaultName.match(sheet->name()).hasMatch() && sheet->usedRange().isValid()) {
            issues.append({Issue::Severity::Tip,
                           i18nc("@info accessibility issue", "Default sheet name"),
                           i18nc("@info accessibility issue", "Give \"%1\" a meaningful name so people know what it contains.", sheet->name()),
                           sheet,
                           CellRange()});
        }
        for (const CellRange &m : sheet->merges()) {
            issues.append({Issue::Severity::Warning,
                           i18nc("@info accessibility issue", "Merged cells: %1", m.toString()),
                           i18nc("@info accessibility issue", "Merged cells make tables harder to navigate with a screen reader."),
                           sheet,
                           m});
        }
        int lowContrast = 0;
        for (auto it = sheet->cells().cbegin(); it != sheet->cells().cend() && lowContrast < 50; ++it) {
            const Cell &cell = it.value();
            if (!cell.hasContent()) {
                continue;
            }
            const CellFormat &f = workbook->format(cell.styleId);
            if (!f.textColor.isValid() && !f.fillColor.isValid()) {
                continue; // automatic colours follow the colour scheme
            }
            const QColor text = f.textColor.isValid() ? f.textColor : QColor(Qt::black);
            const QColor background = f.fillColor.isValid() ? f.fillColor : QColor(Qt::white);
            const double ratio = contrastRatio(text, background);
            if (ratio < 4.5) {
                const CellPosition pos = Sheet::positionFromKey(it.key());
                issues.append({Issue::Severity::Warning,
                               i18nc("@info accessibility issue", "Hard-to-read text contrast: %1", pos.toString()),
                               i18nc("@info accessibility issue", "The contrast ratio is %1:1; use at least 4.5:1.", QLocale().toString(ratio, 'f', 1)),
                               sheet,
                               CellRange(pos)});
                ++lowContrast;
            }
        }
    }
    return issues;
}

} // namespace AccessibilityChecker

AccessibilityPane::AccessibilityPane(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    auto *intro = new QLabel(i18nc("@info", "Inspection results"), this);
    QFont bold = intro->font();
    bold.setBold(true);
    intro->setFont(bold);
    layout->addWidget(intro);
    m_list = new QListWidget(this);
    m_list->setWordWrap(true);
    m_list->setAccessibleName(i18nc("@info:whatsthis accessible name", "Accessibility issues"));
    layout->addWidget(m_list, 1);
    connect(m_list, &QListWidget::itemActivated, this, [this](QListWidgetItem *item) {
        const int index = item->data(Qt::UserRole).toInt();
        if (index >= 0 && index < m_issues.size()) {
            Q_EMIT issueActivated(m_issues[index].sheet, m_issues[index].range);
        }
    });
}

void AccessibilityPane::setIssues(const QList<AccessibilityChecker::Issue> &issues)
{
    m_issues = issues;
    m_list->clear();
    if (issues.isEmpty()) {
        auto *item =
            new QListWidgetItem(QIcon::fromTheme(QStringLiteral("dialog-ok")),
                                i18nc("@info", "No accessibility issues found. People with disabilities should not have difficulty reading this workbook."),
                                m_list);
        item->setFlags(Qt::ItemIsEnabled);
        return;
    }
    for (int i = 0; i < issues.size(); ++i) {
        const auto &issue = issues[i];
        QString icon;
        switch (issue.severity) {
        case AccessibilityChecker::Issue::Severity::Error:
            icon = QStringLiteral("dialog-error");
            break;
        case AccessibilityChecker::Issue::Severity::Warning:
            icon = QStringLiteral("dialog-warning");
            break;
        case AccessibilityChecker::Issue::Severity::Tip:
            icon = QStringLiteral("dialog-information");
            break;
        }
        auto *item =
            new QListWidgetItem(QIcon::fromTheme(icon), issue.title + u'\n' + issue.detail + QStringLiteral(" (") + issue.sheet->name() + u')', m_list);
        item->setData(Qt::UserRole, i);
    }
}
