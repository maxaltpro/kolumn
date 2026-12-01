/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef PACKAGE_H
#define PACKAGE_H

#include <QByteArray>
#include <QHash>
#include <QString>

#include <memory>

class KZip;
class QIODevice;

/**
 * Read access to the ZIP package of an .xlsx or .ods file.
 *
 * KArchive is used first. Some real-world files that Microsoft Excel and LibreOffice
 * accept are rejected by KArchive's sequential header scan; for those, the
 * package is read through the ZIP central directory instead.
 *
 * Hardening: entry names are normalised ("xl\workbook.xml" → "xl/workbook.xml"),
 * every part is limited to MaxPartSize uncompressed bytes (zip bombs), and
 * XML parts with a document type declaration are refused (entity-expansion
 * attacks; neither OOXML nor ODF uses DTDs).
 */
class Package
{
public:
    static constexpr qint64 MaxPartSize = 512LL * 1024 * 1024;

    enum class Error {
        None,
        NotAZip,
        Encrypted, ///< OLE2 container: password-protected OOXML
        LegacyFormat, ///< OLE2 container: Microsoft Excel 97–2003 (.xls)
    };

    Package();
    ~Package();

    bool open(QIODevice *device);
    Error error() const
    {
        return m_error;
    }

    bool contains(const QString &path) const;
    /// Returns the part's bytes, or an empty array if it is missing, too large or refused.
    QByteArray read(const QString &path);
    /// Set when a part was refused for being too large or containing a DTD.
    bool refusedPart() const
    {
        return m_refused;
    }

private:
    struct Entry {
        quint16 method = 0;
        quint32 compressedSize = 0;
        quint32 uncompressedSize = 0;
        quint32 localHeaderOffset = 0;
    };
    bool openCentralDirectory();
    QByteArray readFromCentralDirectory(const Entry &entry);
    static QString normalize(const QString &path);

    std::unique_ptr<KZip> m_zip;
    QHash<QString, QString> m_kzipNames; ///< normalised name → name inside KZip
    QHash<QString, Entry> m_entries; ///< fallback reader
    QByteArray m_data;
    bool m_useFallback = false;
    bool m_refused = false;
    Error m_error = Error::None;
};

#endif // PACKAGE_H
