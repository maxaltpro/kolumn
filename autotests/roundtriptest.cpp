/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/workbook.h"
#include "io/documentio.h"

#include <KZip>

#include <QBuffer>
#include <QTest>

/**
 * Writes a workbook exercising values, formulas, formats and layout in both
 * formats, reads it back and compares.
 */
class RoundTripTest : public QObject
{
    Q_OBJECT

private:
    static void populate(Workbook &wb)
    {
        wb.setDefaultFontFamily(QStringLiteral("Calibri"));
        wb.setDefaultFontSize(11);
        Sheet *s = wb.appendSheet(QStringLiteral("Budget"));
        Sheet *t = wb.appendSheet(QStringLiteral("Other Sheet"));
        t->setTabColor(QColor(0x70AD47));
        t->setHidden(true);

        auto put = [&](Sheet *sheet, int r, int c, const Value &v, const CellFormat &f = CellFormat(), const QString &formula = QString()) {
            Cell cell;
            cell.value = v;
            cell.formula = formula;
            cell.styleId = wb.internFormat(f);
            sheet->setCell(r, c, cell);
        };
        CellFormat header;
        header.bold = true;
        header.fillColor = QColor(0xC6EFCE);
        header.textColor = QColor(0x006100);
        header.horizontalAlignment = CellFormat::HorizontalAlignment::Center;
        header.bottomBorder = CellBorder{CellBorder::Style::Double, QColor()};
        put(s, 0, 0, Value::text(QStringLiteral("Item")), header);
        put(s, 0, 1, Value::text(QStringLiteral("Amount")), header);

        CellFormat money;
        money.numberFormat = QStringLiteral("#,##0.00");
        CellFormat date;
        date.numberFormat = QStringLiteral("yyyy-mm-dd");
        CellFormat pct;
        pct.numberFormat = QStringLiteral("0.0%");
        CellFormat wrapped;
        wrapped.wrapText = true;
        wrapped.italic = true;
        wrapped.fontFamily = QStringLiteral("Liberation Serif");
        wrapped.fontSize = 14;
        wrapped.verticalAlignment = CellFormat::VerticalAlignment::Top;

        put(s, 1, 0, Value::text(QStringLiteral("Rent  with  spaces")), wrapped);
        put(s, 1, 1, Value::number(1250.5), money);
        put(s, 2, 0, Value::text(QStringLiteral("Line one\nLine two")));
        put(s, 2, 1, Value::number(-99.25), money);
        put(s, 3, 0, Value::text(QStringLiteral("Total")));
        put(s, 3, 1, Value(), money, QStringLiteral("SUM(B2:B3)"));
        put(s, 4, 0, Value::number(45306), date);
        put(s, 4, 1, Value::number(0.125), pct);
        put(s, 5, 0, Value::boolean(true));
        put(s, 5, 1, Value(), CellFormat(), QStringLiteral("'Other Sheet'!A1*2"));
        put(s, 6, 0, Value(), CellFormat(), QStringLiteral("XLOOKUP(\"Total\",A1:A4,B1:B4)"));
        put(s, 6, 1, Value(), CellFormat(), QStringLiteral("IF(B4>1000,\"big\",\"small\")"));
        put(t, 0, 0, Value::number(21));
        {
            // An array formula Microsoft Excel computed: kept as an array formula with its cached result.
            Cell array;
            array.formula = QStringLiteral("SUM(B2:B3*{1,2})");
            array.value = array.fileValue = Value::number(1051.0);
            array.hasFileValue = true;
            array.preferFileValue = true;
            array.arrayRange = CellRange(10, 1, 10, 1);
            s->setCell(10, 1, array);
        }

        s->setColumnWidth(0, 120);
        s->setRowHeight(2, 30);
        s->setColumnHidden(5, true);
        s->addMerge(CellRange(8, 0, 8, 2));
        put(s, 8, 0, Value::text(QStringLiteral("Merged")));
        s->setShowGridlines(false);
        s->setFrozen(1, 2);
        wb.properties().title = QStringLiteral("Round trip");
        wb.properties().creator = QStringLiteral("Tester");
        wb.recalculate();
    }

    static void verify(Workbook &wb, DocumentIO::Format format)
    {
        QCOMPARE(wb.sheetCount(), 2);
        Sheet *s = wb.sheet(0);
        Sheet *t = wb.sheet(1);
        QCOMPARE(s->name(), QStringLiteral("Budget"));
        QCOMPARE(t->name(), QStringLiteral("Other Sheet"));
        QVERIFY(t->isHidden());
        QCOMPARE(t->tabColor(), QColor(0x70AD47));

        QCOMPARE(s->cell(0, 0)->value.asText(), QStringLiteral("Item"));
        const CellFormat &header = wb.format(s->cell(0, 0)->styleId);
        QVERIFY(header.bold);
        QCOMPARE(header.fillColor, QColor(0xC6EFCE));
        QCOMPARE(header.textColor, QColor(0x006100));
        QCOMPARE(header.horizontalAlignment, CellFormat::HorizontalAlignment::Center);
        QCOMPARE(header.bottomBorder.style, CellBorder::Style::Double);

        QCOMPARE(s->cell(1, 0)->value.asText(), QStringLiteral("Rent  with  spaces"));
        const CellFormat &wrapped = wb.format(s->cell(1, 0)->styleId);
        QVERIFY(wrapped.wrapText);
        QVERIFY(wrapped.italic);
        QCOMPARE(wrapped.fontFamily, QStringLiteral("Liberation Serif"));
        QCOMPARE(wrapped.fontSize, 14.0);
        QCOMPARE(wrapped.verticalAlignment, CellFormat::VerticalAlignment::Top);
        QCOMPARE(s->cell(2, 0)->value.asText(), QStringLiteral("Line one\nLine two"));

        QCOMPARE(s->cell(1, 1)->value.asNumber(), 1250.5);
        QCOMPARE(wb.format(s->cell(1, 1)->styleId).numberFormat, QStringLiteral("#,##0.00"));
        QCOMPARE(s->cell(3, 1)->formula, QStringLiteral("SUM(B2:B3)"));
        QCOMPARE(wb.cellValue(s, 3, 1).asNumber(), 1151.25);
        QCOMPARE(s->cell(4, 0)->value.asNumber(), 45306.0);
        QCOMPARE(wb.format(s->cell(4, 0)->styleId).numberFormat, QStringLiteral("yyyy-mm-dd"));
        QCOMPARE(s->cell(4, 1)->value.asNumber(), 0.125);
        QCOMPARE(wb.format(s->cell(4, 1)->styleId).numberFormat, QStringLiteral("0.0%"));
        QVERIFY(s->cell(5, 0)->value.isBoolean());
        QCOMPARE(s->cell(5, 1)->formula, QStringLiteral("'Other Sheet'!A1*2"));
        QCOMPARE(wb.cellValue(s, 5, 1).asNumber(), 42.0);
        QCOMPARE(s->cell(6, 0)->formula, QStringLiteral("XLOOKUP(\"Total\",A1:A4,B1:B4)"));
        QCOMPARE(wb.cellValue(s, 6, 0).asNumber(), 1151.25);
        QCOMPARE(wb.cellValue(s, 6, 1).asText(), QStringLiteral("big"));

        QVERIFY(std::abs(s->columnWidth(0) - 120) < 1.0);
        QVERIFY(std::abs(s->rowHeight(2) - 30) < 0.5);
        QVERIFY(s->isColumnHidden(5));
        QCOMPARE(s->merges().size(), 1);
        QCOMPARE(s->merges().first(), CellRange(8, 0, 8, 2));
        QVERIFY(!s->showGridlines());
        QCOMPARE(s->frozenRows(), 1);
        QCOMPARE(s->frozenColumns(), 2);
        QCOMPARE(wb.properties().title, QStringLiteral("Round trip"));
        QCOMPARE(wb.properties().creator, QStringLiteral("Tester"));
        QCOMPARE(wb.defaultFontFamily(), QStringLiteral("Calibri"));
        QVERIFY(s->cell(10, 1)->preferFileValue);
        QCOMPARE(s->cell(10, 1)->formula, QStringLiteral("SUM(B2:B3*{1,2})"));
        QCOMPARE(wb.cellValue(s, 10, 1).asNumber(), 1051.0);
        Q_UNUSED(format)
    }

    static QByteArray save(Workbook &wb, DocumentIO::Format format)
    {
        QByteArray data;
        QBuffer buffer(&data);
        buffer.open(QIODevice::WriteOnly);
        const DocumentIO::Result result = DocumentIO::save(&buffer, format, &wb);
        if (!result.success) {
            qWarning() << result.errorMessage;
        }
        return data;
    }

private Q_SLOTS:
    void roundTrip_data()
    {
        QTest::addColumn<int>("format");
        QTest::newRow("xlsx") << int(DocumentIO::Format::Xlsx);
        QTest::newRow("ods") << int(DocumentIO::Format::Ods);
    }

    void roundTrip()
    {
        QFETCH(int, format);
        const auto fmt = DocumentIO::Format(format);
        Workbook original;
        populate(original);
        QByteArray data = save(original, fmt);
        QVERIFY(!data.isEmpty());

        QBuffer buffer(&data);
        buffer.open(QIODevice::ReadOnly);
        QCOMPARE(DocumentIO::detect(&buffer), fmt);
        buffer.seek(0);
        Workbook loaded;
        const DocumentIO::Result result = DocumentIO::load(&buffer, fmt, &loaded);
        QVERIFY2(result.success, qPrintable(result.errorMessage));
        verify(loaded, fmt);

        // A second generation must be stable.
        QByteArray second = save(loaded, fmt);
        QBuffer buffer2(&second);
        buffer2.open(QIODevice::ReadOnly);
        Workbook again;
        QVERIFY(DocumentIO::load(&buffer2, fmt, &again).success);
        verify(again, fmt);
    }

    void crossFormat()
    {
        // xlsx → ods → xlsx keeps the essentials.
        Workbook original;
        populate(original);
        QByteArray xlsx = save(original, DocumentIO::Format::Xlsx);
        QBuffer b1(&xlsx);
        b1.open(QIODevice::ReadOnly);
        Workbook fromXlsx;
        QVERIFY(DocumentIO::load(&b1, DocumentIO::Format::Xlsx, &fromXlsx).success);
        QByteArray ods = save(fromXlsx, DocumentIO::Format::Ods);
        QBuffer b2(&ods);
        b2.open(QIODevice::ReadOnly);
        Workbook fromOds;
        QVERIFY(DocumentIO::load(&b2, DocumentIO::Format::Ods, &fromOds).success);
        verify(fromOds, DocumentIO::Format::Ods);
    }

    void odsPackageLayout()
    {
        // ODF requires an uncompressed "mimetype" entry first.
        Workbook wb;
        populate(wb);
        QByteArray data = save(wb, DocumentIO::Format::Ods);
        QCOMPARE(data.mid(30, 8), QByteArray("mimetype"));
        QVERIFY(data.mid(38, 46) == QByteArray("application/vnd.oasis.opendocument.spreadsheet"));
    }
};

QTEST_GUILESS_MAIN(RoundTripTest)
#include "roundtriptest.moc"
