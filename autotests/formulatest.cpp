/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/formula/tokenizer.h"
#include "core/workbook.h"
#include "io/formulaconverter.h"

#include <QTest>
#include <QUndoStack>

class FormulaTest : public QObject
{
    Q_OBJECT

private:
    Value eval(const QString &formula)
    {
        Workbook wb;
        Sheet *s = wb.appendSheet(QStringLiteral("Sheet1"));
        Sheet *s2 = wb.appendSheet(QStringLiteral("My Data"));
        // A1:A5 = 1..5, B1 = "apple", B2 = "Banana", C1 = TRUE
        for (int i = 0; i < 5; ++i) {
            Cell c;
            c.value = Value::number(i + 1);
            s->setCell(i, 0, c);
        }
        Cell t;
        t.value = Value::text(QStringLiteral("apple"));
        s->setCell(0, 1, t);
        t.value = Value::text(QStringLiteral("Banana"));
        s->setCell(1, 1, t);
        Cell b;
        b.value = Value::boolean(true);
        s->setCell(0, 2, b);
        Cell other;
        other.value = Value::number(42);
        s2->setCell(0, 0, other);

        Cell f;
        f.formula = formula;
        s->setCell(10, 10, f);
        wb.recalculate();
        return wb.cellValue(s, 10, 10);
    }

private Q_SLOTS:
    void arithmetic_data()
    {
        QTest::addColumn<QString>("formula");
        QTest::addColumn<double>("expected");
        QTest::newRow("precedence") << QStringLiteral("1+2*3") << 7.0;
        QTest::newRow("parens") << QStringLiteral("(1+2)*3") << 9.0;
        QTest::newRow("negation binds tighter than power") << QStringLiteral("-2^2") << 4.0;
        QTest::newRow("power left-assoc") << QStringLiteral("2^3^2") << 64.0;
        QTest::newRow("percent") << QStringLiteral("50%*10") << 5.0;
        QTest::newRow("sum range") << QStringLiteral("SUM(A1:A5)") << 15.0;
        QTest::newRow("sum column") << QStringLiteral("SUM(A:A)") << 15.0;
        QTest::newRow("average") << QStringLiteral("AVERAGE(A1:A5)") << 3.0;
        QTest::newRow("count ignores text") << QStringLiteral("COUNT(A1:B5)") << 5.0;
        QTest::newRow("counta") << QStringLiteral("COUNTA(A1:C5)") << 8.0;
        QTest::newRow("countif") << QStringLiteral("COUNTIF(A1:A5,\">2\")") << 3.0;
        QTest::newRow("sumif") << QStringLiteral("SUMIF(A1:A5,\"<=2\")") << 3.0;
        QTest::newRow("sumifs") << QStringLiteral("SUMIFS(A1:A5,A1:A5,\">1\",A1:A5,\"<5\")") << 9.0;
        QTest::newRow("vlookup exact") << QStringLiteral("VLOOKUP(3,A1:A5,1,FALSE)") << 3.0;
        QTest::newRow("match") << QStringLiteral("MATCH(4,A1:A5,0)") << 4.0;
        QTest::newRow("index") << QStringLiteral("INDEX(A1:A5,2)") << 2.0;
        QTest::newRow("xlookup") << QStringLiteral("XLOOKUP(5,A1:A5,A1:A5)") << 5.0;
        QTest::newRow("round half away") << QStringLiteral("ROUND(2.675,2)") << 2.68;
        QTest::newRow("round negative digits") << QStringLiteral("ROUND(1234,-2)") << 1200.0;
        QTest::newRow("mod negative") << QStringLiteral("MOD(-3,2)") << 1.0;
        QTest::newRow("if") << QStringLiteral("IF(A1>0,10,20)") << 10.0;
        QTest::newRow("cross sheet") << QStringLiteral("'My Data'!A1*2") << 84.0;
        QTest::newRow("date") << QStringLiteral("DATE(2024,1,15)") << 45306.0;
        QTest::newRow("year") << QStringLiteral("YEAR(45306)") << 2024.0;
        QTest::newRow("len") << QStringLiteral("LEN(B1)") << 5.0;
        QTest::newRow("sumproduct") << QStringLiteral("SUMPRODUCT(A1:A3,A1:A3)") << 14.0;
        QTest::newRow("bool arithmetic") << QStringLiteral("C1+1") << 2.0;
        QTest::newRow("array constant") << QStringLiteral("SUM({1,2;3,4})") << 10.0;
        QTest::newRow("pmt") << QStringLiteral("ROUND(PMT(0.05/12,360,200000),2)") << -1073.64;
    }

    void arithmetic()
    {
        QFETCH(QString, formula);
        QFETCH(double, expected);
        const Value v = eval(formula);
        QVERIFY2(v.isNumber(), qPrintable(formula + QStringLiteral(" → ") + v.toText()));
        QCOMPARE(v.asNumber(), expected);
    }

    void textAndErrors()
    {
        QCOMPARE(eval(QStringLiteral("B1&\"-\"&B2")).asText(), QStringLiteral("apple-Banana"));
        QCOMPARE(eval(QStringLiteral("UPPER(B1)")).asText(), QStringLiteral("APPLE"));
        QCOMPARE(eval(QStringLiteral("TEXTJOIN(\",\",TRUE,B1:B3)")).asText(), QStringLiteral("apple,Banana"));
        QCOMPARE(eval(QStringLiteral("1/0")).asError(), Value::Error::DivisionByZero);
        QCOMPARE(eval(QStringLiteral("NOSUCHFUNCTION(1)")).asError(), Value::Error::Name);
        QCOMPARE(eval(QStringLiteral("VLOOKUP(99,A1:A5,1,FALSE)")).asError(), Value::Error::NotAvailable);
        QCOMPARE(eval(QStringLiteral("IFERROR(1/0,\"x\")")).asText(), QStringLiteral("x"));
        QCOMPARE(eval(QStringLiteral("Missing!A1")).asError(), Value::Error::Reference);
        QVERIFY(eval(QStringLiteral("\"abc\"=\"ABC\"")).asBoolean()); // case-insensitive comparison
    }

    void circularReference()
    {
        Workbook wb;
        Sheet *s = wb.appendSheet(QStringLiteral("Sheet1"));
        Cell a;
        a.formula = QStringLiteral("B1+1");
        Cell b;
        b.formula = QStringLiteral("A1+1");
        s->setCell(0, 0, a);
        s->setCell(0, 1, b);
        wb.recalculate();
        QVERIFY(!wb.circularReferences().isEmpty());
    }

    void incrementalRecalc()
    {
        Workbook wb;
        Sheet *a = wb.appendSheet(QStringLiteral("A"));
        Sheet *b = wb.appendSheet(QStringLiteral("B"));
        wb.recalculate();
        wb.setCellInput(a, 0, 0, QStringLiteral("5"));
        wb.setCellInput(a, 0, 1, QStringLiteral("=A1*2"));
        wb.setCellInput(b, 0, 0, QStringLiteral("=SUM(A!A1:B1)"));
        wb.setCellInput(b, 1, 0, QStringLiteral("=A1+1"));
        QCOMPARE(wb.cellValue(b, 1, 0).asNumber(), 16.0);
        wb.setCellInput(a, 0, 0, QStringLiteral("10")); // ripples through a cross-sheet range
        QCOMPARE(wb.cellValue(a, 0, 1).asNumber(), 20.0);
        QCOMPARE(wb.cellValue(b, 0, 0).asNumber(), 30.0);
        QCOMPARE(wb.cellValue(b, 1, 0).asNumber(), 31.0);
        // Replacing a formula drops its old dependencies.
        wb.setCellInput(a, 0, 1, QStringLiteral("1"));
        wb.setCellInput(a, 0, 0, QStringLiteral("0"));
        QCOMPARE(wb.cellValue(a, 0, 1).asNumber(), 1.0);
        QCOMPARE(wb.cellValue(b, 0, 0).asNumber(), 1.0);
        // A cycle created by an edit is detected, and resolved by the next edit.
        wb.setCellInput(a, 0, 0, QStringLiteral("=B1"));
        wb.setCellInput(a, 0, 1, QStringLiteral("=A1"));
        QVERIFY(!wb.circularReferences().isEmpty());
        wb.setCellInput(a, 0, 1, QStringLiteral("7"));
        QVERIFY(wb.circularReferences().isEmpty());
        QCOMPARE(wb.cellValue(a, 0, 0).asNumber(), 7.0);
        // Undo goes through the incremental path too.
        wb.undoStack()->undo();
        QVERIFY(!wb.circularReferences().isEmpty());
    }

    void keepsFileValueWhenUnsupported()
    {
        Workbook wb;
        Sheet *s = wb.appendSheet(QStringLiteral("Sheet1"));
        Cell unknown;
        unknown.formula = QStringLiteral("NOTAFUNCTION(1)");
        unknown.value = unknown.fileValue = Value::number(7);
        unknown.hasFileValue = true;
        s->setCell(0, 0, unknown);
        Cell array;
        array.formula = QStringLiteral("SUM(A1:A3)"); // pretend an array formula Microsoft Excel computed differently
        array.value = array.fileValue = Value::number(99);
        array.hasFileValue = true;
        array.preferFileValue = true;
        s->setCell(1, 0, array);
        Cell typed;
        typed.formula = QStringLiteral("NOTAFUNCTION(2)"); // typed by the user: no file value
        s->setCell(2, 0, typed);
        wb.recalculate();
        QCOMPARE(wb.cellValue(s, 0, 0).asNumber(), 7.0);
        QCOMPARE(wb.cellValue(s, 1, 0).asNumber(), 99.0);
        QCOMPARE(wb.cellValue(s, 2, 0).asError(), Value::Error::Name);
        // Editing the cell switches to Kolumn's own result.
        wb.setCellInput(s, 0, 0, QStringLiteral("=NOTAFUNCTION(1)"));
        QCOMPARE(wb.cellValue(s, 0, 0).asError(), Value::Error::Name);

        // An error where the file had a value: the file's value wins until an input changes.
        Cell input;
        input.value = Value::text(QStringLiteral("x"));
        s->setCell(5, 0, input);
        Cell f;
        f.formula = QStringLiteral("A6*2"); // #VALUE! for Kolumn
        f.value = f.fileValue = Value::number(10);
        f.hasFileValue = true;
        s->setCell(5, 1, f);
        Cell arr;
        arr.formula = QStringLiteral("SUM(A6:A7*2)");
        arr.value = arr.fileValue = Value::number(42);
        arr.hasFileValue = arr.preferFileValue = true;
        s->setCell(5, 2, arr);
        wb.recalculate();
        QCOMPARE(wb.cellValue(s, 5, 1).asNumber(), 10.0);
        QCOMPARE(wb.cellValue(s, 5, 2).asNumber(), 42.0);
        wb.setCellInput(s, 5, 0, QStringLiteral("4")); // inputs changed: stale values are dropped
        QCOMPARE(wb.cellValue(s, 5, 1).asNumber(), 8.0);
        QCOMPARE(wb.cellValue(s, 5, 2).asError(), Value::Error::Value);
    }

    void translate()
    {
        QCOMPARE(Formula::translate(QStringLiteral("A1+$B$2+C$3+$D4"), 1, 1), QStringLiteral("B2+$B$2+D$3+$D5"));
        QCOMPARE(Formula::translate(QStringLiteral("SUM(A1:B2)"), 2, 0), QStringLiteral("SUM(A3:B4)"));
        QCOMPARE(Formula::translate(QStringLiteral("A1"), -1, 0), QStringLiteral("#REF!"));
        QCOMPARE(Formula::translate(QStringLiteral("'My Sheet'!A1"), 0, 1), QStringLiteral("'My Sheet'!B1"));
        QCOMPARE(Formula::translate(QStringLiteral("\"A1\"&A1"), 1, 0), QStringLiteral("\"A1\"&A2"));
    }

    void structureChange()
    {
        using Formula::adjustForStructureChange;
        const QString s = QStringLiteral("Sheet1");
        QCOMPARE(adjustForStructureChange(QStringLiteral("SUM(A1:A10)"), s, s, Qt::Vertical, 4, 2), QStringLiteral("SUM(A1:A12)"));
        QCOMPARE(adjustForStructureChange(QStringLiteral("A5"), s, s, Qt::Vertical, 4, -1), QStringLiteral("#REF!"));
        QCOMPARE(adjustForStructureChange(QStringLiteral("A6"), s, s, Qt::Vertical, 4, -1), QStringLiteral("A5"));
        QCOMPARE(adjustForStructureChange(QStringLiteral("SUM(A1:A10)"), s, s, Qt::Vertical, 2, -3), QStringLiteral("SUM(A1:A7)"));
        QCOMPARE(adjustForStructureChange(QStringLiteral("Other!A5"), s, s, Qt::Vertical, 0, 1), QStringLiteral("Other!A5"));
        QCOMPARE(adjustForStructureChange(QStringLiteral("B1"), s, s, Qt::Horizontal, 0, 1), QStringLiteral("C1"));
    }

    void renameAndUndo()
    {
        Workbook wb;
        Sheet *s1 = wb.appendSheet(QStringLiteral("Sheet1"));
        Sheet *s2 = wb.appendSheet(QStringLiteral("Sheet2"));
        Cell c;
        c.value = Value::number(7);
        s2->setCell(0, 0, c);
        wb.setCellInput(s1, 0, 0, QStringLiteral("=sheet2!A1*2"));
        QCOMPARE(wb.cellValue(s1, 0, 0).asNumber(), 14.0);
        QCOMPARE(s1->cell(0, 0)->formula, QStringLiteral("Sheet2!A1*2"));
        wb.renameSheet(s2, QStringLiteral("Budget 2026"));
        QCOMPARE(s1->cell(0, 0)->formula, QStringLiteral("'Budget 2026'!A1*2"));
        QCOMPARE(wb.cellValue(s1, 0, 0).asNumber(), 14.0);
        wb.undoStack()->undo();
        QCOMPARE(s2->name(), QStringLiteral("Sheet2"));
        wb.insertRows(s2, 0, 1);
        QCOMPARE(s1->cell(0, 0)->formula, QStringLiteral("Sheet2!A2*2"));
        QCOMPARE(wb.cellValue(s1, 0, 0).asNumber(), 14.0);
        wb.undoStack()->undo();
        QCOMPARE(wb.cellValue(s1, 0, 0).asNumber(), 14.0);
        QCOMPARE(s2->cell(0, 0)->value.asNumber(), 7.0);
    }

    void openFormula()
    {
        QCOMPARE(FormulaConverter::toOpenFormula(QStringLiteral("SUM(A1:B2,'My Sheet'!$C$3)")), QStringLiteral("of:=SUM([.A1:.B2];[$'My Sheet'.$C$3])"));
        QCOMPARE(FormulaConverter::fromOpenFormula(QStringLiteral("of:=SUM([.A1:.B2];[$'My Sheet'.$C$3])")), QStringLiteral("SUM(A1:B2,'My Sheet'!$C$3)"));
        QCOMPARE(FormulaConverter::fromOpenFormula(QStringLiteral("of:=IF([.A1]>0;\"a;b\";COM.MICROSOFT.CONCAT([.B1];[.B2]))")),
                 QStringLiteral("IF(A1>0,\"a;b\",CONCAT(B1,B2))"));
        QCOMPARE(FormulaConverter::toOoxml(QStringLiteral("XLOOKUP(A1,B:B,C:C)")), QStringLiteral("_xlfn.XLOOKUP(A1,B:B,C:C)"));
        // Whole columns/rows survive an ODF round trip in their short form.
        for (const QString &f : {QStringLiteral("SUM(2:2)"), QStringLiteral("VLOOKUP(A1,data!$A:$B,2,FALSE)"), QStringLiteral("SUM(B:B)")}) {
            QCOMPARE(FormulaConverter::fromOpenFormula(FormulaConverter::toOpenFormula(f)).remove(u'$'), QString(f).remove(u'$'));
        }
        QCOMPARE(FormulaConverter::fromOoxml(QStringLiteral("_xlfn.XLOOKUP(A1,B:B,C:C)")), QStringLiteral("XLOOKUP(A1,B:B,C:C)"));
    }
};

QTEST_GUILESS_MAIN(FormulaTest)
#include "formulatest.moc"
