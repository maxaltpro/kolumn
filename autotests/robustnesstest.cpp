/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "core/workbook.h"
#include "io/documentio.h"

#include <QBuffer>
#include <QElapsedTimer>
#include <QRandomGenerator>
#include <QTest>

/**
 * Damaged input must fail gracefully, and large workbooks must stay fast.
 */
class RobustnessTest : public QObject
{
    Q_OBJECT

private:
    static QByteArray save(Workbook &wb, DocumentIO::Format format)
    {
        QByteArray data;
        QBuffer buffer(&data);
        buffer.open(QIODevice::WriteOnly);
        DocumentIO::save(&buffer, format, &wb);
        return data;
    }

    static bool load(QByteArray data, DocumentIO::Format format, Workbook &wb)
    {
        QBuffer buffer(&data);
        buffer.open(QIODevice::ReadOnly);
        return DocumentIO::load(&buffer, format, &wb).success;
    }

    static void populate(Workbook &wb, int rows)
    {
        Sheet *s = wb.appendSheet(QStringLiteral("Data"));
        CellFormat money;
        money.numberFormat = QStringLiteral("#,##0.00");
        const int moneyId = wb.internFormat(money);
        for (int r = 0; r < rows; ++r) {
            Cell a;
            a.value = Value::text(QStringLiteral("Item %1").arg(r));
            s->setCell(r, 0, a);
            Cell b;
            b.value = Value::number(r * 1.5);
            b.styleId = moneyId;
            s->setCell(r, 1, b);
            Cell c;
            c.formula = QStringLiteral("B%1*2").arg(r + 1);
            s->setCell(r, 2, c);
            if (r > 0) {
                Cell d;
                d.formula = QStringLiteral("D%1+C%2").arg(r).arg(r + 1); // running total: a long dependency chain
                s->setCell(r, 3, d);
            }
        }
        wb.recalculate();
    }

private Q_SLOTS:
    void garbageInput_data()
    {
        QTest::addColumn<int>("format");
        QTest::newRow("xlsx") << int(DocumentIO::Format::Xlsx);
        QTest::newRow("ods") << int(DocumentIO::Format::Ods);
    }

    void garbageInput()
    {
        QFETCH(int, format);
        const auto fmt = DocumentIO::Format(format);
        Workbook a;
        QVERIFY(!load(QByteArray(), fmt, a));
        Workbook b;
        QVERIFY(!load(QByteArray("this is not a zip file at all"), fmt, b));
    }

    void truncatedAndCorrupted_data()
    {
        garbageInput_data();
    }

    void truncatedAndCorrupted()
    {
        QFETCH(int, format);
        const auto fmt = DocumentIO::Format(format);
        Workbook original;
        populate(original, 200);
        const QByteArray good = save(original, fmt);
        QVERIFY(good.size() > 1000);

        // Truncations at many points: must not crash (success or failure are both fine).
        for (int i = 1; i < 40; ++i) {
            Workbook wb;
            load(good.left(good.size() * i / 40), fmt, wb);
        }
        // Random byte corruption.
        QRandomGenerator rng(12345);
        for (int i = 0; i < 60; ++i) {
            QByteArray bad = good;
            for (int k = 0; k < 8; ++k) {
                bad[rng.bounded(int(bad.size()))] = char(rng.bounded(256));
            }
            Workbook wb;
            load(bad, fmt, wb);
        }
    }

    void largeWorkbook_data()
    {
        garbageInput_data();
    }

    void largeWorkbook()
    {
        QFETCH(int, format);
        const auto fmt = DocumentIO::Format(format);
        constexpr int rows = 25000; // 100 000 cells, 50 000 formulas

        QElapsedTimer timer;
        timer.start();
        Workbook original;
        populate(original, rows);
        const qint64 recalc = timer.restart();
        const QByteArray data = save(original, fmt);
        const qint64 saveTime = timer.restart();
        Workbook loaded;
        QVERIFY(load(data, fmt, loaded));
        const qint64 loadTime = timer.elapsed();
        qInfo("rows=%d build+recalc=%lldms save=%lldms (%lld KiB) load+recalc=%lldms", rows, recalc, saveTime, qint64(data.size() / 1024), loadTime);

        Sheet *s = loaded.sheet(0);
        QCOMPARE(loaded.cellValue(s, rows - 1, 2).asNumber(), (rows - 1) * 3.0);
        // D_n = sum of C_2..C_n = 3 * sum(1..n-1)
        const double expected = 3.0 * (double(rows - 1) * rows / 2.0);
        QCOMPARE(loaded.cellValue(s, rows - 1, 3).asNumber(), expected);
        QVERIFY2(loadTime < 20000, "loading 100k cells took too long");

        // Editing one cell only recalculates its dependents.
        timer.restart();
        loaded.setCellInput(s, rows - 1, 1, QStringLiteral("0")); // affects C_n and D_n only
        const qint64 leafEdit = timer.restart();
        loaded.setCellInput(s, 1, 1, QStringLiteral("100")); // affects C2 and the whole running-total chain D2…Dn
        const qint64 rootEdit = timer.elapsed();
        qInfo("edit leaf=%lldms edit root (25k dependents)=%lldms", leafEdit, rootEdit);
        QVERIFY2(leafEdit < 50, "a leaf edit must not recalculate the whole workbook");
        QCOMPARE(loaded.cellValue(s, rows - 1, 2).asNumber(), 0.0);
        // Compare with a full recalculation.
        const double incremental = loaded.cellValue(s, rows - 1, 3).asNumber();
        loaded.recalculate();
        QCOMPARE(loaded.cellValue(s, rows - 1, 3).asNumber(), incremental);
    }
};

QTEST_GUILESS_MAIN(RobustnessTest)
#include "robustnesstest.moc"
