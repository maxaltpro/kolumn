/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "colorbutton.h"

#include <KLocalizedString>

#include <QColorDialog>
#include <QGridLayout>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QStyle>
#include <QStyleOptionToolButton>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidgetAction>

namespace
{

// The "Office" theme palette and standard colours as shown in Microsoft Excel's colour pickers,
// so documents look the same when exchanged.
const QRgb s_themeColors[] = {0xFFFFFF, 0x000000, 0xE7E6E6, 0x44546A, 0x4472C4, 0xED7D31, 0xA5A5A5, 0xFFC000, 0x5B9BD5, 0x70AD47};
const QRgb s_standardColors[] = {0xC00000, 0xFF0000, 0xFFC000, 0xFFFF00, 0x92D050, 0x00B050, 0x00B0F0, 0x0070C0, 0x002060, 0x7030A0};
const double s_tints[] = {0.8, 0.6, 0.4, -0.25, -0.5};

QColor tinted(const QColor &base, double tint)
{
    float h, s, l, a;
    base.getHslF(&h, &s, &l, &a);
    if (tint > 0) {
        l = l + float(tint) * (1.0f - l);
    } else {
        l = l * float(1.0 + tint);
    }
    return QColor::fromHslF(h, s, l, a);
}

QToolButton *swatch(const QColor &color, QWidget *parent)
{
    auto *button = new QToolButton(parent);
    button->setAutoRaise(true);
    button->setFixedSize(20, 18);
    QPixmap pix(14, 12);
    pix.fill(color);
    {
        QPainter p(&pix);
        // Outline in the scheme's text colour, so light swatches stay visible on dark schemes too.
        QColor outline = parent->palette().color(QPalette::WindowText);
        outline.setAlphaF(0.35f);
        p.setPen(outline);
        p.drawRect(pix.rect().adjusted(0, 0, -1, -1));
    }
    button->setIcon(QIcon(pix));
    button->setIconSize(pix.size());
    button->setToolTip(color.name(QColor::HexRgb).toUpper());
    button->setAccessibleName(color.name(QColor::HexRgb));
    return button;
}

} // namespace

ColorButton::ColorButton(const QIcon &icon, const QString &text, const QString &automaticText, const QColor &initial, QWidget *parent)
    : QToolButton(parent)
    , m_color(initial)
{
    setIcon(icon);
    setText(text);
    setToolTip(text);
    setAccessibleName(text);
    setAutoRaise(true);
    setPopupMode(QToolButton::MenuButtonPopup);
    const int iconSize = style()->pixelMetric(QStyle::PM_SmallIconSize);
    setIconSize(QSize(iconSize, iconSize));
    setMenu(buildMenu(automaticText));
    connect(this, &QToolButton::clicked, this, [this] {
        Q_EMIT colorSelected(m_color);
    });
}

void ColorButton::choose(const QColor &color)
{
    m_color = color;
    menu()->close();
    update();
    Q_EMIT colorSelected(color);
}

QMenu *ColorButton::buildMenu(const QString &automaticText)
{
    auto *menu = new QMenu(this);
    auto *widget = new QWidget(menu);
    auto *layout = new QVBoxLayout(widget);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->setSpacing(4);

    auto *automatic = new QToolButton(widget);
    automatic->setText(automaticText);
    automatic->setAutoRaise(true);
    automatic->setToolButtonStyle(Qt::ToolButtonTextOnly);
    automatic->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(automatic, &QToolButton::clicked, this, [this] {
        choose(QColor());
    });
    layout->addWidget(automatic);

    layout->addWidget(new QLabel(i18nc("@title:group colour picker", "Theme Colors"), widget));
    auto *themeGrid = new QGridLayout;
    themeGrid->setSpacing(1);
    for (int c = 0; c < 10; ++c) {
        const QColor base = QColor::fromRgb(s_themeColors[c]);
        auto *b = swatch(base, widget);
        connect(b, &QToolButton::clicked, this, [this, base] {
            choose(base);
        });
        themeGrid->addWidget(b, 0, c);
        for (int t = 0; t < 5; ++t) {
            const QColor shade = tinted(base, s_tints[t]);
            auto *sb = swatch(shade, widget);
            connect(sb, &QToolButton::clicked, this, [this, shade] {
                choose(shade);
            });
            themeGrid->addWidget(sb, t + 1, c);
        }
    }
    layout->addLayout(themeGrid);

    layout->addWidget(new QLabel(i18nc("@title:group colour picker", "Standard Colors"), widget));
    auto *standard = new QHBoxLayout;
    standard->setSpacing(1);
    for (QRgb rgb : s_standardColors) {
        const QColor color = QColor::fromRgb(rgb);
        auto *b = swatch(color, widget);
        connect(b, &QToolButton::clicked, this, [this, color] {
            choose(color);
        });
        standard->addWidget(b);
    }
    layout->addLayout(standard);

    auto *more = new QToolButton(widget);
    more->setText(i18nc("@action:button", "More Colors…"));
    more->setIcon(QIcon::fromTheme(QStringLiteral("color-picker")));
    more->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    more->setAutoRaise(true);
    more->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(more, &QToolButton::clicked, this, [this] {
        this->menu()->close();
        // QColorDialog is rendered by the platform theme: the KDE colour dialog on Plasma.
        const QColor color = QColorDialog::getColor(m_color.isValid() ? m_color : Qt::black, window(), text());
        if (color.isValid()) {
            choose(color);
        }
    });
    layout->addWidget(more);

    auto *action = new QWidgetAction(menu);
    action->setDefaultWidget(widget);
    menu->addAction(action);
    return menu;
}

void ColorButton::paintEvent(QPaintEvent *event)
{
    QToolButton::paintEvent(event);
    // Colour bar below the icon showing the current colour.
    QStyleOptionToolButton opt;
    initStyleOption(&opt);
    const QRect button = style()->subControlRect(QStyle::CC_ToolButton, &opt, QStyle::SC_ToolButton, this);
    const QSize icon = iconSize();
    const QRect bar(button.center().x() - icon.width() / 2, button.center().y() + icon.height() / 2 - 2, icon.width(), 4);
    QPainter p(this);
    if (m_color.isValid()) {
        p.fillRect(bar, m_color);
    } else {
        QPen pen(palette().color(QPalette::WindowText));
        pen.setStyle(Qt::DotLine);
        p.setPen(pen);
        p.drawRect(bar.adjusted(0, 0, -1, -1));
    }
}
