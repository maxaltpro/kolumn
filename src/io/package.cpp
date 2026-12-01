/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "package.h"

#include "kolumn_core_debug.h"

#include <KZip>

#include <QIODevice>
#include <QtEndian>

#include <zlib.h>

namespace
{
quint16 u16(const QByteArray &d, qsizetype at)
{
    return at + 2 <= d.size() ? qFromLittleEndian<quint16>(d.constData() + at) : 0;
}
quint32 u32(const QByteArray &d, qsizetype at)
{
    return at + 4 <= d.size() ? qFromLittleEndian<quint32>(d.constData() + at) : 0;
}

void collect(const KArchiveDirectory *dir, const QString &prefix, QHash<QString, QString> &names)
{
    for (const QString &name : dir->entries()) {
        const KArchiveEntry *entry = dir->entry(name);
        const QString path = prefix.isEmpty() ? name : prefix + u'/' + name;
        if (entry->isDirectory()) {
            collect(static_cast<const KArchiveDirectory *>(entry), path, names);
        } else {
            names.insert(QString(path).replace(u'\\', u'/'), path);
        }
    }
}

bool hasDocumentTypeDeclaration(const QByteArray &data)
{
    // Only the prolog can contain one; look at the first few kilobytes.
    return data.left(4096).contains("<!DOCTYPE");
}
}

Package::Package() = default;
Package::~Package() = default;

QString Package::normalize(const QString &path)
{
    QString p = path;
    p.replace(u'\\', u'/');
    while (p.startsWith(u'/')) {
        p.remove(0, 1);
    }
    return p;
}

bool Package::open(QIODevice *device)
{
    // KArchive closes the device when it is done with it (e.g. after format detection).
    if (!device->isOpen() && !device->open(QIODevice::ReadOnly)) {
        m_error = Error::NotAZip;
        return false;
    }
    const qint64 start = device->pos();
    m_data = device->readAll();
    device->seek(start);

    // OLE2 compound files: encrypted OOXML or legacy .xls.
    if (m_data.startsWith(QByteArray::fromHex("d0cf11e0a1b11ae1"))) {
        // Encrypted OOXML packages carry an "EncryptionInfo" stream (UTF-16 name in the directory).
        const QByteArray marker = QByteArray::fromRawData(reinterpret_cast<const char *>(u"EncryptionInfo"), 28);
        m_error = m_data.contains(marker) ? Error::Encrypted : Error::LegacyFormat;
        return false;
    }

    m_zip = std::make_unique<KZip>(device);
    if (m_zip->open(QIODevice::ReadOnly)) {
        collect(m_zip->directory(), QString(), m_kzipNames);
        return true;
    }
    qCDebug(KOLUMN_CORE_LOG) << "KZip refused the package (" << m_zip->errorString() << "), reading the central directory";
    m_zip.reset();
    if (openCentralDirectory()) {
        m_useFallback = true;
        return true;
    }
    m_error = Error::NotAZip;
    return false;
}

bool Package::openCentralDirectory()
{
    // End of central directory record: within the last 64 KiB + 22 bytes.
    const qsizetype searchFrom = std::max<qsizetype>(0, m_data.size() - 65557);
    const qsizetype eocd = m_data.lastIndexOf(QByteArray("PK\x05\x06", 4));
    if (eocd < searchFrom || eocd < 0) {
        return false;
    }
    const quint16 count = u16(m_data, eocd + 10);
    const quint32 cdOffset = u32(m_data, eocd + 16);
    qsizetype at = cdOffset;
    for (int i = 0; i < count; ++i) {
        if (u32(m_data, at) != 0x02014b50) {
            return !m_entries.isEmpty();
        }
        Entry e;
        e.method = u16(m_data, at + 10);
        e.compressedSize = u32(m_data, at + 20);
        e.uncompressedSize = u32(m_data, at + 24);
        const quint16 nameLength = u16(m_data, at + 28);
        const quint16 extraLength = u16(m_data, at + 30);
        const quint16 commentLength = u16(m_data, at + 32);
        e.localHeaderOffset = u32(m_data, at + 42);
        const QString name = QString::fromUtf8(m_data.mid(at + 46, nameLength));
        if (!name.endsWith(u'/')) {
            m_entries.insert(normalize(name), e);
        }
        at += 46 + nameLength + extraLength + commentLength;
    }
    return !m_entries.isEmpty();
}

QByteArray Package::readFromCentralDirectory(const Entry &entry)
{
    const qsizetype local = entry.localHeaderOffset;
    if (u32(m_data, local) != 0x04034b50) {
        return QByteArray();
    }
    const qsizetype dataStart = local + 30 + u16(m_data, local + 26) + u16(m_data, local + 28);
    if (dataStart < 0 || dataStart + qsizetype(entry.compressedSize) > m_data.size()) {
        return QByteArray();
    }
    const QByteArray compressed = QByteArray::fromRawData(m_data.constData() + dataStart, entry.compressedSize);
    if (entry.method == 0) {
        return QByteArray(compressed.constData(), compressed.size());
    }
    if (entry.method != 8) {
        return QByteArray(); // only stored and deflate exist in OOXML/ODF packages
    }
    // Raw deflate, never beyond MaxPartSize regardless of what the headers claim.
    z_stream stream{};
    if (inflateInit2(&stream, -MAX_WBITS) != Z_OK) {
        return QByteArray();
    }
    QByteArray out;
    stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(compressed.constData()));
    stream.avail_in = uInt(compressed.size());
    char buffer[65536];
    int status = Z_OK;
    while (status == Z_OK) {
        stream.next_out = reinterpret_cast<Bytef *>(buffer);
        stream.avail_out = sizeof(buffer);
        status = inflate(&stream, Z_NO_FLUSH);
        if (status != Z_OK && status != Z_STREAM_END) {
            break;
        }
        out.append(buffer, qsizetype(sizeof(buffer) - stream.avail_out));
        if (out.size() > MaxPartSize) {
            m_refused = true;
            out.clear();
            break;
        }
        if (stream.avail_in == 0 && status != Z_STREAM_END && stream.avail_out != 0) {
            break; // truncated stream
        }
    }
    inflateEnd(&stream);
    return out;
}

bool Package::contains(const QString &path) const
{
    const QString p = normalize(path);
    return m_useFallback ? m_entries.contains(p) : m_kzipNames.contains(p);
}

QByteArray Package::read(const QString &path)
{
    const QString p = normalize(path);
    QByteArray data;
    if (m_useFallback) {
        const auto it = m_entries.constFind(p);
        if (it == m_entries.constEnd()) {
            return QByteArray();
        }
        if (it->uncompressedSize > MaxPartSize) {
            m_refused = true;
            return QByteArray();
        }
        data = readFromCentralDirectory(it.value());
    } else {
        const auto it = m_kzipNames.constFind(p);
        if (it == m_kzipNames.constEnd()) {
            return QByteArray();
        }
        const KArchiveFile *file = m_zip->directory()->file(it.value());
        if (!file) {
            return QByteArray();
        }
        if (file->size() > MaxPartSize) {
            m_refused = true;
            return QByteArray();
        }
        data = file->data();
    }
    if (p.endsWith(QLatin1String(".xml")) || p.endsWith(QLatin1String(".rels"))) {
        if (hasDocumentTypeDeclaration(data)) {
            m_refused = true;
            return QByteArray();
        }
    }
    return data;
}
