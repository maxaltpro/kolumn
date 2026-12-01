/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "titlestrip.h"

#include "colorschemes.h"

#include <KColorScheme>
#include <KColorUtils>
#include <KConfigGroup>
#include <KSharedConfig>

#include <QAction>
#include <QApplication>
#include <QEvent>
#include <QHBoxLayout>
#include <QPainter>
#include <QStyleOptionToolButton>
#include <QStylePainter>
#include <QToolButton>

namespace
{
/// @p source's shape in @p color (for monochrome icons on a title bar colour they weren't drawn for).
QPixmap tinted(const QPixmap &source, const QColor &color)
{
    QPixmap result = source;
    QPainter p(&result);
    p.setCompositionMode(QPainter::CompositionMode_SourceIn);
    p.fillRect(result.rect(), color);
    return result;
}

/// A tool button that paints its icon in the strip's text colour when the icon theme's colour would vanish.
class StripButton : public QToolButton
{
public:
    explicit StripButton(TitleStrip *strip)
        : QToolButton(strip)
        , m_strip(strip)
    {
        setAutoRaise(true);
        setToolButtonStyle(Qt::ToolButtonIconOnly);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QStylePainter p(this);
        QStyleOptionToolButton opt;
        initStyleOption(&opt);
        if (m_strip->recolorsIcons() && !opt.icon.isNull()) {
            const qreal dpr = devicePixelRatioF();
            const QColor color = palette().color(QPalette::ButtonText);
            QColor disabled = color;
            disabled.setAlphaF(0.45);
            QIcon icon;
            icon.addPixmap(tinted(opt.icon.pixmap(opt.iconSize, dpr, QIcon::Normal), color), QIcon::Normal);
            icon.addPixmap(tinted(opt.icon.pixmap(opt.iconSize, dpr, QIcon::Normal), color), QIcon::Active);
            icon.addPixmap(tinted(opt.icon.pixmap(opt.iconSize, dpr, QIcon::Normal), disabled), QIcon::Disabled);
            opt.icon = icon;
        }
        p.drawComplexControl(QStyle::CC_ToolButton, opt);
    }

private:
    TitleStrip *const m_strip;
};
}

TitleStrip::TitleStrip(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("titleStrip"));
    setAutoFillBackground(true);

    auto *layout = new QHBoxLayout(this);
    // The margins are in the title bar's colour, so nothing separates the strip from the title bar.
    layout->setContentsMargins(4, 3, 4, 3);
    layout->setSpacing(0);

    m_quickAccess = new QWidget(this);
    m_quickAccess->setObjectName(QStringLiteral("quickAccessToolbar"));
    m_quickAccessLayout = new QHBoxLayout(m_quickAccess);
    m_quickAccessLayout->setContentsMargins(0, 0, 0, 0);
    m_quickAccessLayout->setSpacing(1);
    layout->addWidget(m_quickAccess);
    layout->addStretch(1);
    m_centerLayout = new QHBoxLayout;
    layout->addLayout(m_centerLayout);
    layout->addStretch(1);
    m_trailingLayout = new QHBoxLayout;
    m_trailingLayout->setSpacing(1);
    layout->addLayout(m_trailingLayout);

    connect(ColorSchemes::instance(), &ColorSchemes::activeChanged, this, &TitleStrip::updateColors);
    updateColors();
}

QToolButton *TitleStrip::addQuickAccessAction(QAction *action)
{
    auto *button = new StripButton(this);
    button->setParent(m_quickAccess);
    button->setDefaultAction(action);
    button->setAccessibleName(action->iconText());
    m_quickAccessLayout->addWidget(button);
    return button;
}

void TitleStrip::setQuickAccessVisible(bool visible)
{
    m_quickAccess->setVisible(visible);
}

void TitleStrip::setSearchWidget(QWidget *widget)
{
    widget->setParent(this);
    m_centerLayout->addWidget(widget);
}

QToolButton *TitleStrip::addTrailingButton()
{
    auto *button = new StripButton(this);
    m_trailingLayout->addWidget(button);
    return button;
}

bool TitleStrip::recolorsIcons() const
{
    return m_recolorIcons;
}

TitleStrip::Colors TitleStrip::titleBarColors()
{
    // The scheme the window decoration uses: the application's own (Settings ▸ Window
    // Color Scheme) or the desktop's.
    const QString path = qApp->property("KDE_COLOR_SCHEME_PATH").toString();
    const KSharedConfigPtr config =
        path.isEmpty() ? KSharedConfig::openConfig(QStringLiteral("kdeglobals")) : KSharedConfig::openConfig(path, KConfig::SimpleConfig);
    config->reparseConfiguration();

    // As KWin's DecorationPalette: the Header colours when the scheme has them, otherwise [WM].
    Colors colors;
    if (KColorScheme::isColorSetSupported(config, KColorScheme::Header)) {
        const KColorScheme active(QPalette::Active, KColorScheme::Header, config);
        const KColorScheme inactive(QPalette::Inactive, KColorScheme::Header, config);
        colors.activeBackground = active.background().color();
        colors.activeForeground = active.foreground().color();
        colors.inactiveBackground = inactive.background().color();
        colors.inactiveForeground = inactive.foreground().color();
    } else {
        const KColorScheme window(QPalette::Active, KColorScheme::Window, config);
        const KConfigGroup wm(config, QStringLiteral("WM"));
        colors.activeBackground = wm.readEntry("activeBackground", window.background().color());
        colors.activeForeground = wm.readEntry("activeForeground", window.foreground().color());
        colors.inactiveBackground = wm.readEntry("inactiveBackground", colors.activeBackground);
        colors.inactiveForeground = wm.readEntry("inactiveForeground", colors.activeForeground);
    }
    return colors;
}

void TitleStrip::changeEvent(QEvent *event)
{
    if ((event->type() == QEvent::PaletteChange || event->type() == QEvent::ApplicationPaletteChange) && !m_updatingColors) {
        updateColors(); // the colour scheme changed (the desktop's, or the application's)
    }
    QWidget::changeEvent(event);
}

void TitleStrip::updateColors()
{
    m_updatingColors = true;
    const Colors colors = titleBarColors();
    // Icons follow the application palette; on a title bar colour they weren't made for (Malachite's
    // green, Breeze Classic's dark grey), paint them in the title bar's text colour instead.
    const QColor iconColor = QApplication::palette().color(QPalette::Active, QPalette::WindowText);
    const qreal iconContrast = KColorUtils::contrastRatio(iconColor, colors.activeBackground);
    m_recolorIcons = iconContrast < 4.5 && KColorUtils::contrastRatio(colors.activeForeground, colors.activeBackground) > iconContrast;

    QPalette pal;
    pal.setResolveMask(0); // only the roles below; everything else is inherited
    for (const auto group : {QPalette::Active, QPalette::Inactive, QPalette::Disabled}) {
        const bool inactive = group == QPalette::Inactive;
        const QColor background = inactive ? colors.inactiveBackground : colors.activeBackground;
        QColor foreground = inactive ? colors.inactiveForeground : colors.activeForeground;
        if (group == QPalette::Disabled) {
            foreground = KColorUtils::mix(background, foreground, 0.55);
        }
        pal.setColor(group, QPalette::Window, background);
        pal.setColor(group, QPalette::WindowText, foreground);
        pal.setColor(group, QPalette::ButtonText, foreground);
        if (m_recolorIcons) {
            // Hover and press tints in the title bar's text colour, as on Microsoft Excel's coloured title bar.
            pal.setColor(group, QPalette::Highlight, foreground);
        }
    }
    setPalette(pal);
    update();
    m_updatingColors = false;
}
