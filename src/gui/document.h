/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef DOCUMENT_H
#define DOCUMENT_H

#include "io/documentio.h"

#include <QDateTime>
#include <QObject>
#include <QUrl>

class KDirWatch;
class KJob;
class Workbook;

/**
 * A workbook together with its location on disk (or any KIO URL).
 *
 * Local files are read directly and written atomically with QSaveFile;
 * remote URLs go through KIO, whose jobs report progress to Plasma.
 */
class Document : public QObject
{
    Q_OBJECT

public:
    explicit Document(QObject *parent = nullptr);
    ~Document() override;

    /// The name of the user account (full name, else login name): the author when none is configured.
    static QString accountName();
    /// The author stored in documents: the configured author name, else accountName().
    static QString authorName();

    Workbook *workbook() const
    {
        return m_workbook;
    }

    /// Starts an untitled workbook ("Book1", "Book2", …).
    void createNew();

    /// Loads asynchronously; emits loadFinished().
    void load(const QUrl &url);
    /// Saves asynchronously; emits saveFinished().
    void save(const QUrl &url, DocumentIO::Format format);
    /// Saves a copy without changing the document's URL (AutoRecover, Export).
    bool saveCopy(const QString &localPath, DocumentIO::Format format, QString *error = nullptr);

    QUrl url() const
    {
        return m_url;
    }
    DocumentIO::Format format() const
    {
        return m_format;
    }
    bool isUntitled() const
    {
        return m_url.isEmpty();
    }
    bool isModified() const;
    bool isBusy() const
    {
        return m_busy;
    }
    QString displayName() const;
    /// A stable identifier for AutoRecover files.
    QString recoveryKey() const;

    /// Whether the file changed on disk since it was loaded or saved.
    void setWatchForChanges(bool watch);

Q_SIGNALS:
    void loadFinished(bool success, const QString &errorMessage, const QStringList &warnings);
    void saveFinished(bool success, const QString &errorMessage);
    void modifiedChanged(bool modified);
    void urlChanged(const QUrl &url);
    void fileChangedOnDisk();

private:
    void finishLoad(const QByteArray &data, const QUrl &url);
    QByteArray serialize(DocumentIO::Format format, QString *error);
    void updateWatch();

    Workbook *m_workbook;
    QUrl m_url;
    DocumentIO::Format m_format = DocumentIO::Format::Xlsx;
    QString m_untitledName;
    bool m_busy = false;
    KDirWatch *m_dirWatch = nullptr;
    QString m_watchedPath;
    QDateTime m_lastOwnWrite;
    QString m_recoveryKey;
};

#endif // DOCUMENT_H
