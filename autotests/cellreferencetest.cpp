/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "core/cellreference.h"

#include <QTest>

class CellReferenceTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void columnNames()
    {
        QCOMPARE(CellReference::columnName(0), QStringLiteral("A"));
        QCOMPARE(CellReference::columnName(25), QStringLiteral("Z"));
        QCOMPARE(CellReference::columnName(26), QStringLiteral("AA"));
        QCOMPARE(CellReference::columnName(701), QStringLiteral("ZZ"));
        QCOMPARE(CellReference::columnName(702), QStringLiteral("AAA"));
        QCOMPARE(CellReference::columnName(16383), QStringLiteral("XFD"));
        QCOMPARE(CellReference::columnIndex(u"XFD"), 16383);
        QCOMPARE(CellReference::columnIndex(u"xfe"), -1);
        QCOMPARE(CellReference::columnIndex(u"aa"), 26);
    }

    void positions()
    {
        bool absRow = false;
        bool absCol = false;
        const CellPosition p = CellPosition::fromString(u"$B$7", &absRow, &absCol);
        QCOMPARE(p, CellPosition(6, 1));
        QVERIFY(absRow && absCol);
        QVERIFY(!CellPosition::fromString(u"A0").isValid());
        QVERIFY(!CellPosition::fromString(u"A1048577").isValid());
        QVERIFY(CellPosition::fromString(u"A1048576").isValid());
        QCOMPARE(CellPosition(9, 27).toString(), QStringLiteral("AB10"));
    }

    void ranges()
    {
        QCOMPARE(CellRange::fromString(u"B3:A1"), CellRange(0, 0, 2, 1));
        QCOMPARE(CellRange::fromString(u"C:E"), CellRange(0, 2, SheetLimits::MaxRows - 1, 4));
        QCOMPARE(CellRange::fromString(u"2:4"), CellRange(1, 0, 3, SheetLimits::MaxColumns - 1));
        QCOMPARE(CellRange(0, 2, SheetLimits::MaxRows - 1, 4).toString(), QStringLiteral("C:E"));
        QCOMPARE(CellRange(0, 0, 9, 3).toString(), QStringLiteral("A1:D10"));
        QCOMPARE(CellReference::quoteSheetName(QStringLiteral("My Sheet")), QStringLiteral("'My Sheet'"));
        QCOMPARE(CellReference::quoteSheetName(QStringLiteral("Data")), QStringLiteral("Data"));
        QCOMPARE(CellReference::quoteSheetName(QStringLiteral("A1")), QStringLiteral("'A1'"));
    }
};

QTEST_GUILESS_MAIN(CellReferenceTest)
#include "cellreferencetest.moc"
