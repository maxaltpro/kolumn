/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "documentio.h"

#include "odsreader.h"
#include "odswriter.h"
#include "package.h"
#include "xlsxreader.h"
#include "xlsxwriter.h"

#include <KLocalizedString>

#include <QFileInfo>
#include <QIODevice>

namespace DocumentIO
{

Format formatForFileName(const QString &fileName)
{
    const QString suffix = QFileInfo(fileName).suffix().toLower();
    if (suffix == u"xlsx" || suffix == u"xlsm" || suffix == u"xltx" || suffix == u"xltm") {
        return Format::Xlsx;
    }
    if (suffix == u"ods" || suffix == u"ots") {
        return Format::Ods;
    }
    return Format::Unknown;
}

Format formatForMimeType(const QString &mimeType)
{
    if (mimeType == u"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet" || mimeType == u"application/vnd.ms-excel.sheet.macroEnabled.12"
        || mimeType == u"application/vnd.openxmlformats-officedocument.spreadsheetml.template") {
        return Format::Xlsx;
    }
    if (mimeType == u"application/vnd.oasis.opendocument.spreadsheet" || mimeType == u"application/vnd.oasis.opendocument.spreadsheet-template") {
        return Format::Ods;
    }
    return Format::Unknown;
}

QString mimeType(Format format)
{
    switch (format) {
    case Format::Xlsx:
        return QStringLiteral("application/vnd.openxmlformats-officedocument.spreadsheetml.sheet");
    case Format::Ods:
        return QStringLiteral("application/vnd.oasis.opendocument.spreadsheet");
    case Format::Unknown:
        break;
    }
    return QString();
}

QString fileExtension(Format format)
{
    switch (format) {
    case Format::Xlsx:
        return QStringLiteral("xlsx");
    case Format::Ods:
        return QStringLiteral("ods");
    case Format::Unknown:
        break;
    }
    return QString();
}

Format detect(QIODevice *device, const QString &fileName)
{
    Format result = Format::Unknown;
    const qint64 pos = device->pos();
    {
        Package package;
        if (package.open(device)) {
            if (package.contains(QStringLiteral("mimetype"))) {
                result = formatForMimeType(QString::fromLatin1(package.read(QStringLiteral("mimetype"))).trimmed());
            } else if (package.contains(QStringLiteral("[Content_Types].xml"))) {
                result = Format::Xlsx;
            } else if (package.contains(QStringLiteral("content.xml"))) {
                result = Format::Ods;
            }
        }
    }
    if (device->isOpen()) {
        device->seek(pos);
    }
    return result != Format::Unknown ? result : formatForFileName(fileName);
}

QString packageErrorMessage(int packageError, Format format)
{
    switch (Package::Error(packageError)) {
    case Package::Error::Encrypted:
        return i18n("This workbook is protected with a password. Opening encrypted workbooks is not supported yet.");
    case Package::Error::LegacyFormat:
        return i18n(
            "This is a workbook in the old Excel 97–2003 format (.xls), which Kolumn cannot open. "
            "Save it as an Excel Workbook (.xlsx) or OpenDocument Spreadsheet (.ods) in another program first.");
    default:
        return format == Format::Ods ? i18n("The file is not a valid OpenDocument spreadsheet (it is not a ZIP package).")
                                     : i18n("The file is not a valid Excel workbook (it is not a ZIP package).");
    }
}

Result load(QIODevice *device, Format format, Workbook *workbook)
{
    switch (format) {
    case Format::Xlsx:
        return XlsxReader().read(device, workbook);
    case Format::Ods:
        return OdsReader().read(device, workbook);
    case Format::Unknown:
        break;
    }
    Result r;
    r.errorMessage = i18n("The file format is not supported. Kolumn can open Excel Workbooks (.xlsx) and OpenDocument Spreadsheets (.ods).");
    return r;
}

Result save(QIODevice *device, Format format, Workbook *workbook)
{
    switch (format) {
    case Format::Xlsx:
        return XlsxWriter().write(device, workbook);
    case Format::Ods:
        return OdsWriter().write(device, workbook);
    case Format::Unknown:
        break;
    }
    Result r;
    r.errorMessage = i18n("Cannot save in this file format.");
    return r;
}

} // namespace DocumentIO
