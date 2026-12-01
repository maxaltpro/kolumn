/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef COLORSCHEMES_H
#define COLORSCHEMES_H

#include <QObject>
#include <QString>

class KActionMenu;

/**
 * The window colour scheme, chosen in Settings ▸ Window Color Scheme.
 *
 * Offers the desktop's colour schemes through KColorSchemeManager, exactly
 * like Dolphin or Konsole ("Default" follows the system), plus Kolumn's own
 * Malachite: a light scheme with a spreadsheet-green title bar, the way Office
 * applications identify themselves by colour. Malachite ships in Kolumn's
 * data directory, so other applications don't list it.
 *
 * The title bar follows because Plasma's platform integration hands the
 * active scheme file (the KDE_COLOR_SCHEME_PATH application property) to
 * the window manager whenever the application palette changes.
 */
class ColorSchemes : public QObject
{
    Q_OBJECT

public:
    /// Scheme id of Malachite; desktop schemes use their file's base name.
    static inline const QString MalachiteId = QStringLiteral("KolumnMalachite");

    static ColorSchemes *instance();

    /// Applies the scheme saved in the settings. Call once at startup, before showing windows.
    void restore();

    /// Empty when following the desktop, otherwise a scheme id.
    QString activeId() const;

    /// Applies and remembers @p id (empty: follow the desktop). Unknown ids fall back to the desktop scheme.
    void activate(const QString &id);

    /// The Malachite scheme file, or empty if it is missing.
    static QString malachitePath();

    /// A "Window Color Scheme" submenu that stays in sync across windows.
    KActionMenu *createMenu(QObject *parent);

Q_SIGNALS:
    void activeChanged(const QString &id);

private:
    ColorSchemes();
    void apply(const QString &id);

    QString m_activeId;
};

#endif // COLORSCHEMES_H
