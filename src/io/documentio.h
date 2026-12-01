/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef DOCUMENTIO_H
#define DOCUMENTIO_H

#include <QString>
#include <QStringList>

class QIODevice;
class Workbook;

/**
 * Entry points for reading and writing workbooks.
 *
 * Supported formats are Office Open XML spreadsheets (.xlsx, ECMA-376 /
 * ISO/IEC 29500 transitional) and OpenDocument spreadsheets (.ods, ODF 1.3).
 * Both are ZIP packages, which are handled through KArchive.
 */
namespace DocumentIO
{

enum class Format {
    Unknown,
    Xlsx,
    Ods,
};

struct Result {
    bool success = false;
    QString errorMessage;
    /// Non-fatal notes, e.g. features that were dropped while loading.
    QStringList warnings;
};

Format formatForFileName(const QString &fileName);
Format formatForMimeType(const QString &mimeType);
QString mimeType(Format format);
QString fileExtension(Format format);

/// Sniffs the package contents; falls back to the file name.
Format detect(QIODevice *device, const QString &fileName = QString());

Result load(QIODevice *device, Format format, Workbook *workbook);

/// User-facing message for a package that could not be opened.
QString packageErrorMessage(int packageError, Format format);
Result save(QIODevice *device, Format format, Workbook *workbook);

} // namespace DocumentIO

#endif // DOCUMENTIO_H
