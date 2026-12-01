/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef COLORBUTTON_H
#define COLORBUTTON_H

#include <QColor>
#include <QToolButton>

class QMenu;

/**
 * Split button with a colour palette drop-down, like Fill Color and
 * Font Color in Office. Clicking the main part re-applies the last colour.
 * An invalid colour means "Automatic" (font) or "No Fill" (fill).
 */
class ColorButton : public QToolButton
{
    Q_OBJECT

public:
    ColorButton(const QIcon &icon, const QString &text, const QString &automaticText, const QColor &initial, QWidget *parent = nullptr);

    QColor color() const
    {
        return m_color;
    }

Q_SIGNALS:
    void colorSelected(const QColor &color);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    void choose(const QColor &color);
    QMenu *buildMenu(const QString &automaticText);

    QColor m_color;
};

#endif // COLORBUTTON_H
