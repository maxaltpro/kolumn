/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "statusbar.h"

#include "core/numberformat.h"
#include "core/workbook.h"
#include "kolumnsettings.h"

#include <KLocalizedString>

#include <QContextMenuEvent>
#include <QLabel>
#include <QLocale>
#include <QMenu>
#include <QSlider>
#include <QToolButton>

#include <cmath>

namespace
{
// Microsoft Excel's zoom slider maps 10–100 % to the left half and 100–400 % to the right half.
int sliderToZoom(int position)
{
    return position <= 50 ? 10 + position * 90 / 50 : 100 + (position - 50) * 300 / 50;
}
int zoomToSlider(int zoom)
{
    return zoom <= 100 ? (zoom - 10) * 50 / 90 : 50 + (zoom - 100) * 50 / 300;
}
}

StatusBar::StatusBar(QWidget *parent)
    : QStatusBar(parent)
{
    setSizeGripEnabled(false);

    m_mode = new QLabel(this);
    m_mode->setMinimumWidth(m_mode->fontMetrics().horizontalAdvance(QStringLiteral("Ready____")));
    addWidget(m_mode);
    setModeText(i18nc("@info:status cell mode", "Ready"));

    m_circular = new QLabel(this);
    m_circular->hide();
    addWidget(m_circular);

    m_accessibility = new QToolButton(this);
    m_accessibility->setAutoRaise(true);
    m_accessibility->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_accessibility->setIcon(QIcon::fromTheme(QStringLiteral("preferences-desktop-accessibility")));
    connect(m_accessibility, &QToolButton::clicked, this, &StatusBar::accessibilityPaneRequested);
    addWidget(m_accessibility);
    setAccessibilityIssues(0);

    m_statistics = new QLabel(this);
    m_statistics->setTextInteractionFlags(Qt::TextSelectableByMouse);
    addPermanentWidget(m_statistics);

    m_zoomOut = new QToolButton(this);
    m_zoomOut->setAutoRaise(true);
    m_zoomOut->setIcon(QIcon::fromTheme(QStringLiteral("zoom-out")));
    m_zoomOut->setToolTip(i18nc("@info:tooltip", "Zoom Out"));
    m_zoomOut->setAccessibleName(i18nc("@action:button", "Zoom Out"));
    addPermanentWidget(m_zoomOut);

    m_zoomSlider = new QSlider(Qt::Horizontal, this);
    m_zoomSlider->setRange(0, 100);
    m_zoomSlider->setFixedWidth(110);
    m_zoomSlider->setAccessibleName(i18nc("@info:whatsthis accessible name", "Zoom"));
    addPermanentWidget(m_zoomSlider);

    m_zoomIn = new QToolButton(this);
    m_zoomIn->setAutoRaise(true);
    m_zoomIn->setIcon(QIcon::fromTheme(QStringLiteral("zoom-in")));
    m_zoomIn->setToolTip(i18nc("@info:tooltip", "Zoom In"));
    m_zoomIn->setAccessibleName(i18nc("@action:button", "Zoom In"));
    addPermanentWidget(m_zoomIn);

    m_zoomLabel = new QToolButton(this);
    m_zoomLabel->setAutoRaise(true);
    m_zoomLabel->setToolTip(i18nc("@info:tooltip", "Zoom level. Click to open the Zoom dialog."));
    addPermanentWidget(m_zoomLabel);

    connect(m_zoomSlider, &QSlider::valueChanged, this, [this](int value) {
        if (!m_updatingZoom) {
            Q_EMIT zoomRequested(sliderToZoom(value));
        }
    });
    connect(m_zoomOut, &QToolButton::clicked, this, [this] {
        Q_EMIT zoomRequested(std::max(10, (m_zoom - 1) / 10 * 10));
    });
    connect(m_zoomIn, &QToolButton::clicked, this, [this] {
        Q_EMIT zoomRequested(std::min(400, (m_zoom / 10 + 1) * 10));
    });
    connect(m_zoomLabel, &QToolButton::clicked, this, &StatusBar::zoomDialogRequested);
    setZoom(100);
}

void StatusBar::setModeText(const QString &text)
{
    m_mode->setText(text);
}

void StatusBar::setCircularReference(const QString &reference)
{
    m_circular->setVisible(!reference.isEmpty());
    m_circular->setText(i18nc("@info:status", "Circular References: %1", reference));
}

void StatusBar::setAccessibilityIssues(int count)
{
    if (count == 0) {
        m_accessibility->setText(i18nc("@info:status", "Accessibility: Good to go"));
    } else {
        m_accessibility->setText(i18nc("@info:status", "Accessibility: Investigate"));
    }
    m_accessibility->setToolTip(
        i18ncp("@info:tooltip", "%1 accessibility issue found. Click to review.", "%1 accessibility issues found. Click to review.", count));
}

void StatusBar::setZoom(int percent)
{
    m_zoom = percent;
    m_updatingZoom = true;
    m_zoomSlider->setValue(zoomToSlider(percent));
    m_zoomLabel->setText(QLocale().toString(percent) + u'%');
    m_updatingZoom = false;
}

void StatusBar::updateStatistics(Workbook *workbook, Sheet *sheet, const QList<CellRange> &ranges)
{
    m_workbook = workbook;
    m_sheet = sheet;
    m_ranges = ranges;
    if (!workbook || !sheet) {
        m_statistics->clear();
        return;
    }

    int count = 0;
    int numericCount = 0;
    double sum = 0;
    double minimum = 0;
    double maximum = 0;
    QString numberFormat;
    QSet<quint64> seen;
    bool multiple = ranges.size() > 1;
    for (const CellRange &r : ranges) {
        multiple |= !r.isSingleCell();
        sheet->forEachCellIn(r, [&](int row, int column, const Cell &cell) {
            if (!cell.hasContent() || seen.contains(Sheet::key(row, column))) {
                return;
            }
            seen.insert(Sheet::key(row, column));
            const Value v = workbook->cellValue(sheet, row, column);
            if (v.isEmpty()) {
                return;
            }
            ++count;
            if (v.isNumber()) {
                const double n = v.asNumber();
                if (numericCount == 0) {
                    minimum = maximum = n;
                    numberFormat = workbook->format(cell.styleId).numberFormat;
                }
                minimum = std::min(minimum, n);
                maximum = std::max(maximum, n);
                sum += n;
                ++numericCount;
            }
        });
    }
    // Like Microsoft Excel, statistics appear only for multi-cell selections with at least two values.
    if (!multiple || count < 2) {
        m_statistics->clear();
        return;
    }
    const QLocale locale;
    auto fmt = [&](double n) {
        // Use the first number's format so currency/dates read naturally.
        if (!numberFormat.isEmpty() && numberFormat != u"General") {
            return NumberFormat::format(Value::number(n), numberFormat, locale, workbook->date1904()).text;
        }
        return locale.toString(n, 'g', 12);
    };
    QStringList parts;
    if (KolumnSettings::showAverage() && numericCount > 0) {
        parts << i18nc("@info:status", "Average: %1", fmt(sum / numericCount));
    }
    if (KolumnSettings::showCount()) {
        parts << i18nc("@info:status", "Count: %1", locale.toString(count));
    }
    if (KolumnSettings::showNumericalCount()) {
        parts << i18nc("@info:status", "Numerical Count: %1", locale.toString(numericCount));
    }
    if (KolumnSettings::showMinimum() && numericCount > 0) {
        parts << i18nc("@info:status", "Min: %1", fmt(minimum));
    }
    if (KolumnSettings::showMaximum() && numericCount > 0) {
        parts << i18nc("@info:status", "Max: %1", fmt(maximum));
    }
    if (KolumnSettings::showSum() && numericCount > 0) {
        parts << i18nc("@info:status", "Sum: %1", fmt(sum));
    }
    m_statistics->setText(parts.join(QStringLiteral("    ")));
}

void StatusBar::contextMenuEvent(QContextMenuEvent *event)
{
    // "Customize Status Bar", as in Microsoft Excel.
    QMenu menu(this);
    menu.setTitle(i18nc("@title:menu", "Customize Status Bar"));
    struct Entry {
        QString text;
        bool (*get)();
        void (*set)(bool);
    };
    const QList<Entry> entries = {
        {i18nc("@option:check status bar statistic", "Average"), &KolumnSettings::showAverage, &KolumnSettings::setShowAverage},
        {i18nc("@option:check status bar statistic", "Count"), &KolumnSettings::showCount, &KolumnSettings::setShowCount},
        {i18nc("@option:check status bar statistic", "Numerical Count"), &KolumnSettings::showNumericalCount, &KolumnSettings::setShowNumericalCount},
        {i18nc("@option:check status bar statistic", "Minimum"), &KolumnSettings::showMinimum, &KolumnSettings::setShowMinimum},
        {i18nc("@option:check status bar statistic", "Maximum"), &KolumnSettings::showMaximum, &KolumnSettings::setShowMaximum},
        {i18nc("@option:check status bar statistic", "Sum"), &KolumnSettings::showSum, &KolumnSettings::setShowSum},
    };
    menu.addSection(i18nc("@title:menu", "Customize Status Bar"));
    for (const Entry &e : entries) {
        QAction *action = menu.addAction(e.text);
        action->setCheckable(true);
        action->setChecked(e.get());
        auto setter = e.set;
        connect(action, &QAction::toggled, this, [this, setter](bool on) {
            setter(on);
            KolumnSettings::self()->save();
            updateStatistics(m_workbook, m_sheet, m_ranges);
        });
    }
    menu.exec(event->globalPos());
}
