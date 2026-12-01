/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SEARCH_H
#define SEARCH_H

#include "cellreference.h"

#include <QList>
#include <QLocale>
#include <QString>

class Sheet;
class Workbook;

/**
 * Find & Replace with Microsoft Excel's options (Home ▸ Find & Select).
 */
namespace Search
{

struct Options {
    QString pattern; ///< Supports Microsoft Excel wildcards: * ? and ~ to escape
    bool matchCase = false;
    bool entireCell = false;
    bool byColumns = false; ///< Search order: by rows (default) or by columns
    bool inFormulas = true; ///< Look in: formulas (input text) or values (displayed text)
    bool wholeWorkbook = false; ///< Within: sheet or workbook
};

struct Match {
    Sheet *sheet;
    CellPosition position;
    QString text; ///< The text that matched (input or displayed)
};

/// All matching cells, in search order, starting with the first sheet in scope.
QList<Match> findAll(Workbook *workbook, Sheet *currentSheet, const Options &options, const QLocale &locale = QLocale());

/// The next match after @p from (wrapping around), or an invalid position.
Match findNext(Workbook *workbook,
               Sheet *currentSheet,
               const CellPosition &from,
               const Options &options,
               bool backwards = false,
               const QLocale &locale = QLocale());

/// Whether @p text matches.
bool matches(const QString &text, const Options &options);

/// Replaces every occurrence in @p text (or the whole text with entireCell).
QString replaced(const QString &text, const QString &replacement, const Options &options);

} // namespace Search

#endif // SEARCH_H
