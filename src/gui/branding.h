/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef BRANDING_H
#define BRANDING_H

#include <QPalette>

/**
 * The surfaces where Office applications show their brand colour (the File
 * tab and the File view's sidebar) use the colour scheme's accent instead:
 * Plasma's accent colour, or green with Kolumn's Malachite scheme.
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
}

#endif // BRANDING_H
