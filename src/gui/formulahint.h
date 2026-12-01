/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FORMULAHINT_H
#define FORMULAHINT_H

#include <QString>

class QLineEdit;

/**
 * Shows the syntax of the function surrounding the cursor while a formula is
 * typed, with the current argument in bold (like Microsoft Excel's ScreenTips).
 */
namespace FormulaHint
{
/// Returns the rich-text hint for the text up to @p cursor, or an empty string.
QString hintFor(const QString &text, int cursor);

/// Updates (or hides) the tooltip below @p editor.
void update(QLineEdit *editor);

/// True if the cursor position expects an operand, so clicking a cell may insert a reference.
bool expectsReference(const QString &text, int cursor);
}

#endif // FORMULAHINT_H
