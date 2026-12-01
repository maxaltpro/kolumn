/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "core/formula/tokenizer.h"
#include "core/workbook.h"
#include "io/documentio.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QRegularExpression>
#include <QTest>

/**
 * Opt-in corpus test: set KOLUMN_CORPUS to a directory of .xlsx/.ods files
 * (e.g. the Apache POI and LibreOffice regression files). Every file is
 * loaded, saved in its own format, reloaded and compared.
 *
 * Unreadable files are fine (corpora contain deliberately broken ones);
 * crashes, hangs and data changes on save are not.
 */
class CorpusTest : public QObject
{
    Q_OBJECT

private:
    /// Cells whose value legitimately changes on recalculation: volatile
    /// functions and everything that (transitively) refers to them.
    static QSet<QPair<Sheet *, quint64>> volatileCells(Workbook &wb)
    {
        static const QRegularExpression volatileCall(QStringLiteral("\\b(NOW|TODAY|RAND|RANDBETWEEN)\\("));
        QSet<QPair<Sheet *, quint64>> tainted;
        for (int i = 0; i < wb.sheetCount(); ++i) {
            Sheet *s = wb.sheet(i);
            for (auto it = s->cells().cbegin(); it != s->cells().cend(); ++it) {
                if (it.value().hasFormula() && volatileCall.match(it.value().formula).hasMatch()) {
                    tainted.insert({s, it.key()});
                }
            }
        }
        bool grew = !tainted.isEmpty();
        for (int round = 0; grew && round < 50; ++round) {
            grew = false;
            for (int i = 0; i < wb.sheetCount(); ++i) {
                Sheet *s = wb.sheet(i);
                for (auto it = s->cells().cbegin(); it != s->cells().cend(); ++it) {
                    if (!it.value().hasFormula() || tainted.contains({s, it.key()})) {
                        continue;
                    }
                    for (const Formula::Token &t : Formula::tokenize(it.value().formula)) {
                        if (t.type != Formula::Token::Type::Reference || t.referenceError) {
                            continue;
                        }
                        Sheet *target = t.hasSheet ? wb.sheetByName(t.sheet) : s;
                        const CellRange range = t.range();
                        const bool hit = std::any_of(tainted.cbegin(), tainted.cend(), [&](const QPair<Sheet *, quint64> &v) {
                            return v.first == target && range.contains(Sheet::positionFromKey(v.second));
                        });
                        if (hit) {
                            tainted.insert({s, it.key()});
                            grew = true;
                            break;
                        }
                    }
                }
            }
        }
        return tainted;
    }

    static QStringList dump(Workbook &wb)
    {
        const QSet<QPair<Sheet *, quint64>> skip = volatileCells(wb);
        QStringList lines;
        for (int i = 0; i < wb.sheetCount(); ++i) {
            Sheet *s = wb.sheet(i);
            lines.append(QStringLiteral("sheet %1").arg(s->name()));
            QList<quint64> keys = s->cells().keys();
            std::sort(keys.begin(), keys.end());
            for (quint64 k : std::as_const(keys)) {
                const Cell &c = s->cells().value(k);
                if (!c.hasContent() || skip.contains({s, k})) {
                    continue;
                }
                const CellPosition p = Sheet::positionFromKey(k);
                const QString value = wb.cellValue(s, p.row, p.column).toText();
                // Long values are compared by hash to keep memory bounded.
                const QString shown = value.size() > 200
                    ? QString::fromLatin1(QCryptographicHash::hash(value.toUtf8(), QCryptographicHash::Sha1).toHex()) + QStringLiteral("…")
                    : value;
                lines.append(QStringLiteral("%1!%2 f=%3 v=%4").arg(s->name(), p.toString(), c.formula, shown));
            }
        }
        return lines;
    }

private Q_SLOTS:
    void corpus()
    {
        const QString root = qEnvironmentVariable("KOLUMN_CORPUS");
        if (root.isEmpty()) {
            QSKIP("Set KOLUMN_CORPUS to a directory of spreadsheets to run this test.");
        }
        QStringList files;
        QDirIterator it(root, {QStringLiteral("*.xlsx"), QStringLiteral("*.ods")}, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            files.append(it.next());
        }
        std::sort(files.begin(), files.end());

        int loaded = 0;
        qint64 formulaCells = 0;
        qint64 nameErrors = 0;
        int rejected = 0;
        int roundTripped = 0;
        QStringList changed;
        QStringList slow;
        QStringList rejectedNames;
        for (const QString &path : std::as_const(files)) {
            fprintf(stderr, "CORPUS %s\n", qPrintable(path)); // identifies the file if we crash
            QFile file(path);
            if (!file.open(QIODevice::ReadOnly)) {
                continue;
            }
            QByteArray data = file.readAll();
            QBuffer in(&data);
            in.open(QIODevice::ReadOnly);
            const DocumentIO::Format format = DocumentIO::detect(&in, path);
            in.seek(0);
            QElapsedTimer timer;
            timer.start();
            Workbook wb;
            const DocumentIO::Result result = DocumentIO::load(&in, format, &wb);
            const qint64 ms = timer.elapsed();
            if (ms > 3000) {
                slow.append(QStringLiteral("%1 (%2 ms)").arg(QFileInfo(path).fileName()).arg(ms));
            }
            if (!result.success) {
                ++rejected;
                rejectedNames.append(QFileInfo(path).fileName() + QStringLiteral(": ") + result.errorMessage);
                continue;
            }
            ++loaded;
            for (int i = 0; i < wb.sheetCount(); ++i) {
                Sheet *s = wb.sheet(i);
                for (auto cit = s->cells().cbegin(); cit != s->cells().cend(); ++cit) {
                    if (cit.value().hasFormula()) {
                        ++formulaCells;
                        const CellPosition p = Sheet::positionFromKey(cit.key());
                        const Value v = wb.cellValue(s, p.row, p.column);
                        if (v.isError() && v.asError() == Value::Error::Name) {
                            ++nameErrors;
                        }
                    }
                }
            }

            // Save in the same format and reload: content must survive.
            QByteArray saved;
            QBuffer out(&saved);
            out.open(QIODevice::WriteOnly);
            if (!DocumentIO::save(&out, format, &wb).success) {
                changed.append(QFileInfo(path).fileName() + QStringLiteral(": save failed"));
                continue;
            }
            QBuffer back(&saved);
            back.open(QIODevice::ReadOnly);
            Workbook reloaded;
            if (!DocumentIO::load(&back, format, &reloaded).success) {
                changed.append(QFileInfo(path).fileName() + QStringLiteral(": reload failed"));
                continue;
            }
            const QStringList before = dump(wb);
            const QStringList after = dump(reloaded);
            if (before != after) {
                int firstDiff = 0;
                while (firstDiff < std::min(before.size(), after.size()) && before[firstDiff] == after[firstDiff]) {
                    ++firstDiff;
                }
                changed.append(
                    QStringLiteral("%1: %2 → %3")
                        .arg(QFileInfo(path).fileName(), before.value(firstDiff, QStringLiteral("<none>")), after.value(firstDiff, QStringLiteral("<none>"))));
            } else {
                ++roundTripped;
            }
        }
        qInfo("files=%lld loaded=%d rejected=%d round-trip-identical=%d changed=%lld slow=%lld",
              qint64(files.size()),
              loaded,
              rejected,
              roundTripped,
              qint64(changed.size()),
              qint64(slow.size()));
        qInfo("formula cells=%lld showing #NAME?=%lld", formulaCells, nameErrors);
        for (const QString &r : std::as_const(rejectedNames)) {
            qInfo("REJECTED %s", qPrintable(r));
        }
        for (const QString &c : std::as_const(changed)) {
            qInfo("CHANGED %s", qPrintable(c));
        }
        for (const QString &s : std::as_const(slow)) {
            qInfo("SLOW %s", qPrintable(s));
        }
        QVERIFY2(changed.isEmpty(), "some files changed content when saved and reloaded");
    }
};

QTEST_GUILESS_MAIN(CorpusTest)
#include "corpustest.moc"
