/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cellformat.h"

bool operator==(const CellFormat &a, const CellFormat &b)
{
    return a.fontFamily == b.fontFamily && a.fontSize == b.fontSize && a.bold == b.bold && a.italic == b.italic && a.strikeOut == b.strikeOut
        && a.underline == b.underline && a.textColor == b.textColor && a.fillColor == b.fillColor && a.horizontalAlignment == b.horizontalAlignment
        && a.verticalAlignment == b.verticalAlignment && a.wrapText == b.wrapText && a.shrinkToFit == b.shrinkToFit && a.indent == b.indent
        && a.rotation == b.rotation && a.leftBorder == b.leftBorder && a.rightBorder == b.rightBorder && a.topBorder == b.topBorder
        && a.bottomBorder == b.bottomBorder && a.numberFormat == b.numberFormat && a.locked == b.locked && a.hidden == b.hidden;
}

static size_t hashColor(const QColor &c)
{
    return c.isValid() ? c.rgba() : 0;
}

static size_t hashBorder(const CellBorder &b)
{
    return qHashMulti(0, static_cast<int>(b.style), hashColor(b.color));
}

size_t qHash(const CellFormat &f, size_t seed)
{
    seed = qHashMulti(seed, f.fontFamily, f.fontSize, f.bold, f.italic, f.strikeOut, static_cast<int>(f.underline), hashColor(f.textColor));
    seed = qHashMulti(seed,
                      hashColor(f.fillColor),
                      static_cast<int>(f.horizontalAlignment),
                      static_cast<int>(f.verticalAlignment),
                      f.wrapText,
                      f.shrinkToFit,
                      f.indent,
                      f.rotation);
    seed = qHashMulti(seed, hashBorder(f.leftBorder), hashBorder(f.rightBorder), hashBorder(f.topBorder), hashBorder(f.bottomBorder));
    return qHashMulti(seed, f.numberFormat, f.locked, f.hidden);
}
