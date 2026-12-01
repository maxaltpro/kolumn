/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "document.h"

#include "core/workbook.h"
#include "kolumn_debug.h"
#include "kolumnsettings.h"

#include <KDirWatch>
#include <KIO/StoredTransferJob>
#include <KLocalizedString>
#include <KRecentDocument>

#include <KUser>
#include <QBuffer>

#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QUndoStack>
#include <QUuid>

namespace
{
int s_untitledCounter = 0;
}

Document::Document(QObject *parent)
    : QObject(parent)
    , m_workbook(new Workbook(this))
    , m_recoveryKey(QUuid::createUuid().toString(QUuid::WithoutBraces))
{
    connect(m_workbook->undoStack(), &QUndoStack::cleanChanged, this, [this](bool clean) {
        Q_EMIT modifiedChanged(!clean);
    });
    m_format = KolumnSettings::defaultFormat() == KolumnSettings::EnumDefaultFormat::Ods ? DocumentIO::Format::Ods : DocumentIO::Format::Xlsx;
}

Document::~Document() = default;

void Document::createNew()
{
    m_untitledName = i18nc("@title default name of a new workbook, %1 is a number", "Book%1", ++s_untitledCounter);
    const int sheets = KolumnSettings::defaultSheetCount();
    for (int i = 0; i < sheets; ++i) {
        m_workbook->appendSheet(m_workbook->uniqueSheetName());
    }
    m_workbook->properties().created = QDateTime::currentDateTime();
    m_workbook->properties().creator = authorName();
    m_workbook->undoStack()->setClean();
}

QString Document::accountName()
{
    const KUser user;
    const QString fullName = user.property(KUser::FullName).toString().trimmed();
    return fullName.isEmpty() ? user.loginName() : fullName;
}

QString Document::authorName()
{
    const QString configured = KolumnSettings::userName().trimmed();
    return configured.isEmpty() ? accountName() : configured;
}

bool Document::isModified() const
{
    return !m_workbook->undoStack()->isClean();
}

QString Document::displayName() const
{
    if (m_url.isEmpty()) {
        return m_untitledName;
    }
    return m_url.fileName();
}

QString Document::recoveryKey() const
{
    return m_recoveryKey;
}

void Document::load(const QUrl &url)
{
    m_busy = true;
    if (url.isLocalFile()) {
        QFile file(url.toLocalFile());
        if (!file.open(QIODevice::ReadOnly)) {
            m_busy = false;
            Q_EMIT loadFinished(false, i18n("Could not open %1: %2", url.toDisplayString(QUrl::PreferLocalFile), file.errorString()), {});
            return;
        }
        finishLoad(file.readAll(), url);
        return;
    }
    KIO::StoredTransferJob *job = KIO::storedGet(url, KIO::NoReload);
    connect(job, &KJob::result, this, [this, job, url] {
        if (job->error()) {
            m_busy = false;
            Q_EMIT loadFinished(false, job->errorString(), {});
            return;
        }
        finishLoad(job->data(), url);
    });
}

void Document::finishLoad(const QByteArray &data, const QUrl &url)
{
    QByteArray copy = data;
    QBuffer buffer(&copy);
    buffer.open(QIODevice::ReadOnly);
    const DocumentIO::Format format = DocumentIO::detect(&buffer, url.fileName());
    buffer.seek(0);

    // Load into a fresh workbook so a failure leaves the current one untouched.
    auto *loaded = new Workbook(this);
    const DocumentIO::Result result = DocumentIO::load(&buffer, format, loaded);
    m_busy = false;
    if (!result.success) {
        delete loaded;
        Q_EMIT loadFinished(false, result.errorMessage, result.warnings);
        return;
    }
    Workbook *old = m_workbook;
    m_workbook = loaded;
    connect(m_workbook->undoStack(), &QUndoStack::cleanChanged, this, [this](bool clean) {
        Q_EMIT modifiedChanged(!clean);
    });
    old->deleteLater();

    m_url = url;
    m_format = format;
    KRecentDocument::add(url, QStringLiteral("pro.maxalt.kolumn"));
    updateWatch();
    Q_EMIT urlChanged(url);
    Q_EMIT loadFinished(true, QString(), result.warnings);
}

QByteArray Document::serialize(DocumentIO::Format format, QString *error)
{
    m_workbook->properties().modified = QDateTime::currentDateTime();
    m_workbook->properties().lastModifiedBy = authorName();
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    const DocumentIO::Result result = DocumentIO::save(&buffer, format, m_workbook);
    if (!result.success) {
        if (error) {
            *error = result.errorMessage;
        }
        return QByteArray();
    }
    return data;
}

bool Document::saveCopy(const QString &localPath, DocumentIO::Format format, QString *error)
{
    const QByteArray data = serialize(format, error);
    if (data.isEmpty()) {
        return false;
    }
    QSaveFile file(localPath);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        if (error) {
            *error = file.errorString();
        }
        return false;
    }
    return true;
}

void Document::save(const QUrl &url, DocumentIO::Format format)
{
    QString error;
    const QByteArray data = serialize(format, &error);
    if (data.isEmpty()) {
        Q_EMIT saveFinished(false, error);
        return;
    }
    auto succeed = [this, url, format] {
        m_busy = false;
        const bool urlChangedFlag = m_url != url;
        m_url = url;
        m_format = format;
        m_workbook->undoStack()->setClean();
        KRecentDocument::add(url, QStringLiteral("pro.maxalt.kolumn"));
        m_lastOwnWrite = QDateTime::currentDateTime();
        updateWatch();
        if (urlChangedFlag) {
            Q_EMIT urlChanged(url);
        }
        Q_EMIT saveFinished(true, QString());
    };

    m_busy = true;
    if (url.isLocalFile()) {
        QSaveFile file(url.toLocalFile());
        if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
            m_busy = false;
            Q_EMIT saveFinished(false, i18n("Could not save %1: %2", url.toDisplayString(QUrl::PreferLocalFile), file.errorString()));
            return;
        }
        succeed();
        return;
    }
    KIO::StoredTransferJob *job = KIO::storedPut(data, url, -1, KIO::Overwrite);
    connect(job, &KJob::result, this, [this, job, succeed] {
        if (job->error()) {
            m_busy = false;
            Q_EMIT saveFinished(false, job->errorString());
            return;
        }
        succeed();
    });
}

void Document::setWatchForChanges(bool watch)
{
    if (!watch) {
        if (m_dirWatch && !m_watchedPath.isEmpty()) {
            m_dirWatch->removeFile(m_watchedPath);
        }
        m_watchedPath.clear();
        return;
    }
    updateWatch();
}

void Document::updateWatch()
{
    if (!KolumnSettings::watchFilesForChanges() || !m_url.isLocalFile()) {
        return;
    }
    if (!m_dirWatch) {
        m_dirWatch = new KDirWatch(this);
        auto changed = [this](const QString &path) {
            if (path != m_watchedPath) {
                return;
            }
            // Ignore the notification caused by our own save.
            if (m_lastOwnWrite.isValid() && m_lastOwnWrite.msecsTo(QDateTime::currentDateTime()) < 2000) {
                return;
            }
            Q_EMIT fileChangedOnDisk();
        };
        connect(m_dirWatch, &KDirWatch::dirty, this, changed);
        connect(m_dirWatch, &KDirWatch::created, this, changed);
    }
    if (!m_watchedPath.isEmpty()) {
        m_dirWatch->removeFile(m_watchedPath);
    }
    m_watchedPath = m_url.toLocalFile();
    m_dirWatch->addFile(m_watchedPath);
}
