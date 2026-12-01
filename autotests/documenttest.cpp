/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "gui/document.h"
#include "core/workbook.h"

#include <KLocalizedString>

#include <QFile>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QUndoStack>

/**
 * Loading and saving, including the failure paths.
 */
class DocumentTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        KLocalizedString::setApplicationDomain("kolumn");
    }

    void missingFile()
    {
        Document doc;
        doc.createNew();
        QSignalSpy spy(&doc, &Document::loadFinished);
        doc.load(QUrl::fromLocalFile(QStringLiteral("/nonexistent/nothing.xlsx")));
        QTRY_COMPARE(spy.count(), 1);
        QVERIFY(!spy.first().at(0).toBool());
        QVERIFY(!spy.first().at(1).toString().isEmpty());
        QVERIFY(doc.isUntitled()); // the current document is untouched
    }

    void corruptFileKeepsDocument()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("broken.xlsx"));
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("PK\x03\x04 definitely not a real zip");
        f.close();

        Document doc;
        doc.createNew();
        doc.workbook()->setCellInput(doc.workbook()->sheet(0), 0, 0, QStringLiteral("precious"));
        QSignalSpy spy(&doc, &Document::loadFinished);
        doc.load(QUrl::fromLocalFile(path));
        QTRY_COMPARE(spy.count(), 1);
        QVERIFY(!spy.first().at(0).toBool());
        QCOMPARE(doc.workbook()->sheet(0)->cell(0, 0)->value.asText(), QStringLiteral("precious"));
    }

    void contentDetectionBeatsExtension()
    {
        // An .xlsx file misnamed as .ods still opens.
        QTemporaryDir dir;
        Document source;
        source.createNew();
        source.workbook()->setCellInput(source.workbook()->sheet(0), 0, 0, QStringLiteral("42"));
        const QString xlsx = dir.filePath(QStringLiteral("real.xlsx"));
        QVERIFY(source.saveCopy(xlsx, DocumentIO::Format::Xlsx));
        const QString misnamed = dir.filePath(QStringLiteral("misnamed.ods"));
        QVERIFY(QFile::copy(xlsx, misnamed));

        Document doc;
        QSignalSpy spy(&doc, &Document::loadFinished);
        doc.load(QUrl::fromLocalFile(misnamed));
        QTRY_COMPARE(spy.count(), 1);
        QVERIFY(spy.first().at(0).toBool());
        QCOMPARE(doc.format(), DocumentIO::Format::Xlsx);
        QCOMPARE(doc.workbook()->cellValue(doc.workbook()->sheet(0), 0, 0).asNumber(), 42.0);
    }

    void unwritableLocation()
    {
        Document doc;
        doc.createNew();
        doc.workbook()->setCellInput(doc.workbook()->sheet(0), 0, 0, QStringLiteral("x"));
        QVERIFY(doc.isModified());
        QSignalSpy spy(&doc, &Document::saveFinished);
        doc.save(QUrl::fromLocalFile(QStringLiteral("/proc/kolumn-cannot-write-here.xlsx")), DocumentIO::Format::Xlsx);
        QTRY_COMPARE(spy.count(), 1);
        QVERIFY(!spy.first().at(0).toBool());
        QVERIFY(!spy.first().at(1).toString().isEmpty());
        QVERIFY(doc.isModified()); // still unsaved
        QVERIFY(doc.isUntitled());
        QVERIFY(!doc.isBusy());
    }

    void saveMarksCleanAndSwitchesFormat()
    {
        QTemporaryDir dir;
        Document doc;
        doc.createNew();
        doc.workbook()->setCellInput(doc.workbook()->sheet(0), 0, 0, QStringLiteral("=1+1"));
        const QUrl url = QUrl::fromLocalFile(dir.filePath(QStringLiteral("saved.ods")));
        QSignalSpy urlSpy(&doc, &Document::urlChanged);
        QSignalSpy saved(&doc, &Document::saveFinished);
        doc.save(url, DocumentIO::Format::Ods);
        QTRY_COMPARE(saved.count(), 1);
        QVERIFY(saved.first().at(0).toBool());
        QCOMPARE(urlSpy.count(), 1);
        QVERIFY(!doc.isModified());
        QCOMPARE(doc.format(), DocumentIO::Format::Ods);
        QCOMPARE(doc.displayName(), QStringLiteral("saved.ods"));
        // Undo after saving makes it modified again.
        doc.workbook()->undoStack()->undo();
        QVERIFY(doc.isModified());
    }
};

QTEST_MAIN(DocumentTest)
#include "documenttest.moc"
