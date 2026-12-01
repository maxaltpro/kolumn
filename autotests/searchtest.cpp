/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "core/search.h"
#include "core/workbook.h"

#include <QTest>

class SearchTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void wildcards()
    {
        Search::Options o;
        o.pattern = QStringLiteral("gr*y");
        QVERIFY(Search::matches(QStringLiteral("The GREY cat"), o));
        o.matchCase = true;
        QVERIFY(!Search::matches(QStringLiteral("The GREY cat"), o));
        o.matchCase = false;
        o.entireCell = true;
        QVERIFY(!Search::matches(QStringLiteral("The grey cat"), o));
        QVERIFY(Search::matches(QStringLiteral("grey"), o));
        o.entireCell = false;
        o.pattern = QStringLiteral("~*");
        QVERIFY(Search::matches(QStringLiteral("5*3"), o));
        QVERIFY(!Search::matches(QStringLiteral("53"), o));
        o.pattern = QStringLiteral("b?t");
        QCOMPARE(Search::replaced(QStringLiteral("bat bit but"), QStringLiteral("x\\1"), o), QStringLiteral("x\\1 x\\1 x\\1"));
    }

    void findInWorkbook()
    {
        Workbook wb;
        Sheet *a = wb.appendSheet(QStringLiteral("A"));
        Sheet *b = wb.appendSheet(QStringLiteral("B"));
        auto put = [&](Sheet *s, int r, int c, const QString &input) {
            wb.setCellInput(s, r, c, input);
        };
        put(a, 0, 0, QStringLiteral("apple"));
        put(a, 1, 1, QStringLiteral("=UPPER(A1)"));
        put(a, 2, 0, QStringLiteral("pineapple"));
        put(b, 0, 0, QStringLiteral("Apple pie"));

        Search::Options o;
        o.pattern = QStringLiteral("apple");
        QCOMPARE(Search::findAll(&wb, a, o).size(), 2); // formulas: "=UPPER(A1)" does not contain "apple"
        o.inFormulas = false;
        QCOMPARE(Search::findAll(&wb, a, o).size(), 3); // values: "APPLE" now matches
        o.wholeWorkbook = true;
        const QList<Search::Match> all = Search::findAll(&wb, a, o);
        QCOMPARE(all.size(), 4);
        QCOMPARE(all.last().sheet, b);

        // Find Next wraps around and continues on the next sheet.
        Search::Match m = Search::findNext(&wb, a, CellPosition(1, 1), o);
        QCOMPARE(m.position, CellPosition(2, 0));
        m = Search::findNext(&wb, a, CellPosition(2, 0), o);
        QCOMPARE(m.sheet, b);
        o.byColumns = true;
        o.wholeWorkbook = false;
        m = Search::findNext(&wb, a, CellPosition(0, 0), o);
        QCOMPARE(m.position, CellPosition(2, 0)); // column A first
    }
};

QTEST_GUILESS_MAIN(SearchTest)
#include "searchtest.moc"
