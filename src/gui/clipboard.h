/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef CLIPBOARD_H
#define CLIPBOARD_H

#include "core/cellreference.h"

class QMimeData;
class Sheet;
class Workbook;

/**
 * Copy and paste between Kolumn, other spreadsheets and any application.
 *
 * Copying produces three flavours: Kolumn's own format (formulas and
 * formatting, references adjusted on paste), HTML (keeps formatting when
 * pasting into word processors or other spreadsheets) and tab-separated
 * plain text.
 */
namespace Clipboard
{

constexpr const char *MimeType = "application/x-kolumn-cells";

enum class PasteMode {
    All,
    Values,
    Formulas,
    Formats,
    AllExceptBorders,
};

QMimeData *copy(Workbook *workbook, Sheet *sheet, const CellRange &range);

/**
 * Pastes @p mime with its top-left corner at @p target. If @p cutSource is
 * valid and the data comes from this workbook, the source cells are cleared
 * (move semantics). Returns the pasted range.
 */
CellRange paste(Workbook *workbook,
                Sheet *sheet,
                const CellPosition &target,
                const QMimeData *mime,
                PasteMode mode = PasteMode::All,
                bool transpose = false,
                Sheet *cutSheet = nullptr,
                const CellRange &cutSource = CellRange());

} // namespace Clipboard

#endif // CLIPBOARD_H
