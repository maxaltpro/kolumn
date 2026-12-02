/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/workbook.h"
#include "io/documentio.h"

#include <QBuffer>
#include <QTest>
#include <QUndoStack>

/**
 * AutoFilter and multi-level sorting: matching, hiding rows, undo, structure
 * changes and both file formats.
 */
class FilterTest : public QObject
{
    Q_OBJECT

private:
    // Region | Units | Date, five data rows (one with a blank region).
    static Sheet *populate(Workbook &wb)
    {
        wb.initializeEmpty();
        Sheet *s = wb.sheet(0);
        const QStringList rows[] = {
            {QStringLiteral("Region"), QStringLiteral("Units"), QStringLiteral("Date")},
            {QStringLiteral("North"), QStringLiteral("30"), QStringLiteral("2024-01-15")},
            {QStringLiteral("south"), QStringLiteral("10"), QStringLiteral("2024-02-20")},
            {QStringLiteral("East"), QStringLiteral("20"), QStringLiteral("2025-01-05")},
            {QString(), QStringLiteral("40"), QStringLiteral("2025-03-01")},
            {QStringLiteral("North"), QStringLiteral("5"), QStringLiteral("2024-01-31")},
        };
        int r = 0;
        for (const QStringList &row : rows) {
            for (int c = 0; c < row.size(); ++c) {
                if (!row.at(c).isEmpty()) {
                    wb.setCellInput(s, r, c, row.at(c));
                }
            }
            ++r;
        }
        wb.setAutoFilter(s, CellRange(0, 0, 5, 2));
        return s;
    }

    static QList<int> visibleRows(const Sheet *s)
    {
        QList<int> rows;
        for (int r = 1; r <= 5; ++r) {
            if (!s->isRowHidden(r)) {
                rows.append(r);
            }
        }
        return rows;
    }

    static FilterColumn custom(std::initializer_list<FilterCriterion> criteria, bool matchAll = false)
    {
        FilterColumn column;
        column.type = FilterColumn::Type::Custom;
        column.criteria = criteria;
        column.matchAll = matchAll;
        return column;
    }

    static bool reload(Workbook &from, DocumentIO::Format format, Workbook &to)
    {
        QByteArray data;
        QBuffer out(&data);
        out.open(QIODevice::WriteOnly);
        if (!DocumentIO::save(&out, format, &from).success) {
            return false;
        }
        QBuffer in(&data);
        in.open(QIODevice::ReadOnly);
        return DocumentIO::load(&in, format, &to).success;
    }

private Q_SLOTS:
    void wildcards()
    {
        QVERIFY(Filter::wildcardMatch(QStringLiteral("sea?"), QStringLiteral("Seat")));
        QVERIFY(!Filter::wildcardMatch(QStringLiteral("sea?"), QStringLiteral("sea")));
        QVERIFY(Filter::wildcardMatch(QStringLiteral("*east"), QStringLiteral("Northeast")));
        QVERIFY(Filter::wildcardMatch(QStringLiteral("what~?"), QStringLiteral("What?")));
        QVERIFY(!Filter::wildcardMatch(QStringLiteral("what~?"), QStringLiteral("Whats")));
        QVERIFY(Filter::wildcardMatch(QStringLiteral("a.b"), QStringLiteral("a.b")));
        QVERIFY(!Filter::wildcardMatch(QStringLiteral("a.b"), QStringLiteral("axb")));
    }

    void valueFilter()
    {
        Workbook wb;
        Sheet *s = populate(wb);
        FilterColumn north;
        north.values = {QStringLiteral("north")}; // case-insensitive
        wb.setFilterColumn(s, 0, &north);
        QCOMPARE(visibleRows(s), (QList<int>{1, 5}));
        QCOMPARE(wb.filterRecordCounts(s), qMakePair(5, 2));

        FilterColumn blanks;
        blanks.blanks = true;
        blanks.values = {QStringLiteral("East")};
        wb.setFilterColumn(s, 0, &blanks);
        QCOMPARE(visibleRows(s), (QList<int>{3, 4}));

        // Undo steps back through the filters; the header row never hides.
        wb.undoStack()->undo();
        QCOMPARE(visibleRows(s), (QList<int>{1, 5}));
        wb.undoStack()->undo();
        QCOMPARE(visibleRows(s), (QList<int>{1, 2, 3, 4, 5}));
        QVERIFY(!s->isRowHidden(0));
        wb.undoStack()->redo();
        QCOMPARE(visibleRows(s), (QList<int>{1, 5}));
    }

    void filtersAreAdditive()
    {
        Workbook wb;
        Sheet *s = populate(wb);
        FilterColumn north;
        north.values = {QStringLiteral("North")};
        wb.setFilterColumn(s, 0, &north);
        const FilterColumn big = custom({{FilterCriterion::Operator::GreaterThan, QStringLiteral("10")}});
        wb.setFilterColumn(s, 1, &big);
        QCOMPARE(visibleRows(s), (QList<int>{1}));

        wb.setFilterColumn(s, 0, nullptr);
        QCOMPARE(visibleRows(s), (QList<int>{1, 3, 4}));
        wb.clearFilters(s);
        QCOMPARE(visibleRows(s), (QList<int>{1, 2, 3, 4, 5}));
        QVERIFY(s->autoFilter().isValid()); // the buttons stay
    }

    void customFilters()
    {
        Workbook wb;
        Sheet *s = populate(wb);
        using Op = FilterCriterion::Operator;

        FilterColumn f = custom({{Op::GreaterThanOrEqual, QStringLiteral("10")}, {Op::LessThan, QStringLiteral("30")}}, true);
        wb.setFilterColumn(s, 1, &f);
        QCOMPARE(visibleRows(s), (QList<int>{2, 3}));
        wb.setFilterColumn(s, 1, nullptr);

        f = custom({{Op::Equal, QStringLiteral("5")}, {Op::Equal, QStringLiteral("40")}});
        wb.setFilterColumn(s, 1, &f);
        QCOMPARE(visibleRows(s), (QList<int>{4, 5}));
        wb.setFilterColumn(s, 1, nullptr);

        f = custom({{Op::Equal, QStringLiteral("*th")}}); // ends with
        wb.setFilterColumn(s, 0, &f);
        QCOMPARE(visibleRows(s), (QList<int>{1, 2, 5}));
        f = custom({{Op::NotEqual, QStringLiteral("n*")}}); // does not begin with; blanks qualify
        wb.setFilterColumn(s, 0, &f);
        QCOMPARE(visibleRows(s), (QList<int>{2, 3, 4}));
        f = custom({{Op::NotEqual, QString()}}); // non-blanks
        wb.setFilterColumn(s, 0, &f);
        QCOMPARE(visibleRows(s), (QList<int>{1, 2, 3, 5}));
        f = custom({{Op::Equal, QStringLiteral(" ")}}); // blanks, as Microsoft Excel writes them
        wb.setFilterColumn(s, 0, &f);
        QCOMPARE(visibleRows(s), (QList<int>{4}));
    }

    void dateGroups()
    {
        Workbook wb;
        Sheet *s = populate(wb);
        FilterColumn f;
        f.dateGroups = {{FilterDateGroup::Grouping::Year, 2025, 1, 1}, {FilterDateGroup::Grouping::Month, 2024, 1, 1}};
        wb.setFilterColumn(s, 2, &f);
        QCOMPARE(visibleRows(s), (QList<int>{1, 3, 4, 5}));
        f.dateGroups = {{FilterDateGroup::Grouping::Day, 2024, 2, 20}};
        wb.setFilterColumn(s, 2, &f);
        QCOMPARE(visibleRows(s), (QList<int>{2}));
    }

    void reapplyAndRemove()
    {
        Workbook wb;
        Sheet *s = populate(wb);
        FilterColumn north;
        north.values = {QStringLiteral("North")};
        wb.setFilterColumn(s, 0, &north);
        // Edits don't filter again by themselves.
        wb.setCellInput(s, 1, 0, QStringLiteral("West"));
        QCOMPARE(visibleRows(s), (QList<int>{1, 5}));
        wb.reapplyFilter(s);
        QCOMPARE(visibleRows(s), (QList<int>{5}));

        wb.setAutoFilter(s, CellRange());
        QVERIFY(!s->autoFilter().isValid());
        QCOMPARE(visibleRows(s), (QList<int>{1, 2, 3, 4, 5}));
        wb.undoStack()->undo();
        QVERIFY(s->autoFilter().isFiltered());
        QCOMPARE(visibleRows(s), (QList<int>{5}));
    }

    void structureChanges()
    {
        Workbook wb;
        Sheet *s = populate(wb);
        const FilterColumn big = custom({{FilterCriterion::Operator::GreaterThan, QStringLiteral("10")}});
        wb.setFilterColumn(s, 1, &big);

        wb.insertRows(s, 0, 2);
        QCOMPARE(s->autoFilter().range, CellRange(2, 0, 7, 2));
        wb.insertColumns(s, 0, 1);
        QCOMPARE(s->autoFilter().range, CellRange(2, 1, 7, 3));
        QVERIFY(s->autoFilter().columnFilter(2));
        wb.insertColumns(s, 2, 1); // inside the range, before the filtered column
        QCOMPARE(s->autoFilter().range, CellRange(2, 1, 7, 4));
        QVERIFY(s->autoFilter().columnFilter(3));
        QVERIFY(!s->autoFilter().columnFilter(2));
        wb.removeColumns(s, 3, 1); // the filtered column itself
        QCOMPARE(s->autoFilter().range, CellRange(2, 1, 7, 3));
        QVERIFY(!s->autoFilter().isFiltered());
        wb.removeRows(s, 4, 2);
        QCOMPARE(s->autoFilter().range, CellRange(2, 1, 5, 3));
        wb.removeRows(s, 1, 2); // the header row
        QVERIFY(!s->autoFilter().isValid());
        wb.undoStack()->undo();
        QCOMPARE(s->autoFilter().range, CellRange(2, 1, 5, 3));
    }

    void sortLevels()
    {
        Workbook wb;
        Sheet *s = populate(wb);
        // Region ascending (blank last), then Units descending.
        wb.sortRange(s, CellRange(0, 0, 5, 2), {{0, true}, {1, false}}, true);
        QStringList regions;
        QList<double> units;
        for (int r = 1; r <= 5; ++r) {
            regions.append(wb.displayText(s, r, 0));
            units.append(wb.cellValue(s, r, 1).asNumber());
        }
        QCOMPARE(regions, (QStringList{QStringLiteral("East"), QStringLiteral("North"), QStringLiteral("North"), QStringLiteral("south"), QString()}));
        QCOMPARE(units, (QList<double>{20, 30, 5, 10, 40}));
        wb.undoStack()->undo();
        QCOMPARE(wb.cellValue(s, 1, 1).asNumber(), 30.0);
    }

    void sortLeavesHiddenRows()
    {
        Workbook wb;
        Sheet *s = populate(wb);
        FilterColumn north;
        north.values = {QStringLiteral("North")};
        wb.setFilterColumn(s, 0, &north); // rows 1 and 5 visible: units 30 and 5
        wb.sortRange(s, s->autoFilter().range, 1, true, true);
        QList<double> units;
        for (int r = 1; r <= 5; ++r) {
            units.append(wb.cellValue(s, r, 1).asNumber());
        }
        // Only the visible rows traded places.
        QCOMPARE(units, (QList<double>{5, 10, 20, 40, 30}));
        QCOMPARE(visibleRows(s), (QList<int>{1, 5}));
    }

    void currentRegion()
    {
        Workbook wb;
        Sheet *s = populate(wb);
        wb.setCellInput(s, 8, 0, QStringLiteral("apart"));
        wb.setCellInput(s, 6, 3, QStringLiteral("diagonal")); // touches the block's corner
        QCOMPARE(s->currentRegion({2, 1}), CellRange(0, 0, 6, 3));
        QCOMPARE(s->currentRegion({8, 0}), CellRange(8, 0, 8, 0));
        QVERIFY(!s->currentRegion({20, 20}).isValid());
    }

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
        using Op = FilterCriterion::Operator;
        Workbook wb;
        Sheet *s = populate(wb);
        wb.renameSheet(s, QStringLiteral("Q4 'Sales'"));
        FilterColumn regions;
        regions.values = {QStringLiteral("North"), QStringLiteral("East")};
        regions.blanks = true;
        wb.setFilterColumn(s, 0, &regions);
        const FilterColumn units = custom({{Op::GreaterThanOrEqual, QStringLiteral("20")}, {Op::NotEqual, QStringLiteral("40")}}, true);
        wb.setFilterColumn(s, 1, &units);
        QCOMPARE(visibleRows(s), (QList<int>{1, 3}));

        Workbook loaded;
        QVERIFY(reload(wb, fmt, loaded));
        Sheet *l = loaded.sheet(0);
        QCOMPARE(l->autoFilter(), s->autoFilter());
        QCOMPARE(visibleRows(l), (QList<int>{1, 3}));
        // The loaded filter is live: clearing it shows the rows again.
        loaded.clearFilters(l);
        QCOMPARE(visibleRows(l), (QList<int>{1, 2, 3, 4, 5}));

        // Alternatives (Or) and a filter without criteria survive too.
        wb.clearFilters(s);
        const FilterColumn either = custom({{Op::Equal, QStringLiteral("s*")}, {Op::Equal, QString()}});
        wb.setFilterColumn(s, 0, &either);
        Workbook second;
        QVERIFY(reload(wb, fmt, second));
        QCOMPARE(second.sheet(0)->autoFilter(), s->autoFilter());
        QCOMPARE(visibleRows(second.sheet(0)), (QList<int>{2, 4}));

        wb.clearFilters(s);
        Workbook third;
        QVERIFY(reload(wb, fmt, third));
        QCOMPARE(third.sheet(0)->autoFilter().range, CellRange(0, 0, 5, 2));
        QVERIFY(!third.sheet(0)->autoFilter().isFiltered());
    }

    void dateGroupsBecomeValuesInOds()
    {
        Workbook wb;
        Sheet *s = populate(wb);
        FilterColumn f;
        f.dateGroups = {{FilterDateGroup::Grouping::Year, 2025, 1, 1}};
        wb.setFilterColumn(s, 2, &f);
        Workbook xlsx;
        QVERIFY(reload(wb, DocumentIO::Format::Xlsx, xlsx));
        QCOMPARE(xlsx.sheet(0)->autoFilter(), s->autoFilter());

        Workbook ods;
        QVERIFY(reload(wb, DocumentIO::Format::Ods, ods));
        const FilterColumn *column = ods.sheet(0)->autoFilter().columnFilter(2);
        QVERIFY(column);
        QCOMPARE(column->values.size(), 2);
        ods.reapplyFilter(ods.sheet(0));
        QCOMPARE(visibleRows(ods.sheet(0)), (QList<int>{3, 4}));
    }
};

QTEST_GUILESS_MAIN(FilterTest)
#include "filtertest.moc"
