/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef BRANDING_H
#define BRANDING_H

#include <KColorUtils>

#include <QPalette>

/**
 * Where Office applications show their brand colour (the File view's
 * sidebar), Kolumn stays in the colour scheme: a gentle accent normally, and
 * the full accent green only with Kolumn's Malachite scheme, matching its
 * green title bar like Microsoft Excel's Colorful theme.
 * Kolumn has no colours of its own outside its icon and Malachite.
 */
namespace Branding
{
/// The accent (selection) colours of @p base as window, button and view colours.
/// Only those roles are set, so the widget keeps inheriting all others.
inline QPalette accentPalette(const QPalette &base)
{
    QPalette pal;
    pal.setResolveMask(0);
    for (const auto group : {QPalette::Active, QPalette::Inactive, QPalette::Disabled}) {
        const QColor accent = base.color(group, QPalette::Highlight);
        const QColor onAccent = base.color(group, QPalette::HighlightedText);
        for (const auto role : {QPalette::Window, QPalette::Button, QPalette::Base}) {
            pal.setColor(group, role, accent);
        }
        for (const auto role : {QPalette::WindowText, QPalette::ButtonText, QPalette::Text}) {
            pal.setColor(group, role, onAccent);
        }
        // Selected items stand out from the accent by moving away from its text colour.
        pal.setColor(group, QPalette::Highlight, onAccent.lightness() > accent.lightness() ? accent.darker(135) : accent.lighter(135));
        pal.setColor(group, QPalette::HighlightedText, onAccent);
    }
    return pal;
}

/// The window colours of @p base, with selection as a light accent tint under normal text:
/// the accent shows without the contrast problems of text on a saturated accent.
inline QPalette gentleAccentPalette(const QPalette &base)
{
    QPalette pal;
    pal.setResolveMask(0);
    for (const auto group : {QPalette::Active, QPalette::Inactive, QPalette::Disabled}) {
        const QColor window = base.color(group, QPalette::Window);
        const QColor text = base.color(group, QPalette::WindowText);
        pal.setColor(group, QPalette::Base, window);
        pal.setColor(group, QPalette::Text, text);
        pal.setColor(group, QPalette::Highlight, KColorUtils::mix(window, base.color(group, QPalette::Highlight), 0.25));
        pal.setColor(group, QPalette::HighlightedText, text);
    }
    return pal;
}
}

#endif // BRANDING_H
