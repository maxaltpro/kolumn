/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "core/formula/parser.h"
#include "core/workbook.h"

#include <QRandomGenerator>
#include <QTest>
#include <QUndoStack>

/**
 * Randomised hardening tests:
 *  - the formula engine must survive arbitrary input;
 *  - any sequence of edits must undo back to the exact starting state and
 *    redo to the exact final state.
 */
class StressTest : public QObject
{
    Q_OBJECT

private:
    /// A canonical text dump of the whole workbook (contents, formats, layout).
    static QString snapshot(Workbook &wb)
    {
        QString out;
        for (int i = 0; i < wb.sheetCount(); ++i) {
            Sheet *s = wb.sheet(i);
            out += QStringLiteral("## %1 hidden=%2 frozen=%3,%4\n").arg(s->name()).arg(s->isHidden()).arg(s->frozenRows()).arg(s->frozenColumns());
            QList<quint64> keys = s->cells().keys();
            std::sort(keys.begin(), keys.end());
            for (quint64 k : std::as_const(keys)) {
                const Cell &c = s->cells().value(k);
                const CellFormat &f = wb.format(c.styleId);
                out += QStringLiteral("%1 [%2] {%3} b%4 fill%5 nf=%6 → %7\n")
                           .arg(Sheet::positionFromKey(k).toString(), c.formula, c.value.toText())
                           .arg(f.bold)
                           .arg(f.fillColor.name(), f.numberFormat, wb.cellValue(s, Sheet::positionFromKey(k).row, Sheet::positionFromKey(k).column).toText());
            }
            for (auto it = s->columnWidths().cbegin(); it != s->columnWidths().cend(); ++it) {
                out += QStringLiteral("col %1=%2\n").arg(it.key()).arg(it.value());
            }
            for (auto it = s->rowHeights().cbegin(); it != s->rowHeights().cend(); ++it) {
                out += QStringLiteral("row %1=%2\n").arg(it.key()).arg(it.value());
            }
            for (const CellRange &m : s->merges()) {
                out += QStringLiteral("merge %1\n").arg(m.toString());
            }
        }
        return out;
    }

    static QString randomFormula(QRandomGenerator &rng, int depth = 0)
    {
        static const QStringList atoms = {QStringLiteral("A1"),
                                          QStringLiteral("B2:C5"),
                                          QStringLiteral("$A$1"),
                                          QStringLiteral("Sheet2!A1"),
                                          QStringLiteral("'S 3'!B1:B9"),
                                          QStringLiteral("A:A"),
                                          QStringLiteral("3:3"),
                                          QStringLiteral("42"),
                                          QStringLiteral("1.5E3"),
                                          QStringLiteral("\"text\""),
                                          QStringLiteral("TRUE"),
                                          QStringLiteral("#N/A"),
                                          QStringLiteral("{1,2;3,4}"),
                                          QStringLiteral("-7"),
                                          QStringLiteral("0")};
        static const QStringList ops = {QStringLiteral("+"),
                                        QStringLiteral("-"),
                                        QStringLiteral("*"),
                                        QStringLiteral("/"),
                                        QStringLiteral("^"),
                                        QStringLiteral("&"),
                                        QStringLiteral("="),
                                        QStringLiteral("<>"),
                                        QStringLiteral("<="),
                                        QStringLiteral("%")};
        static const QStringList functions = {QStringLiteral("SUM"),
                                              QStringLiteral("IF"),
                                              QStringLiteral("VLOOKUP"),
                                              QStringLiteral("INDEX"),
                                              QStringLiteral("TEXT"),
                                              QStringLiteral("MID"),
                                              QStringLiteral("DATE"),
                                              QStringLiteral("XLOOKUP"),
                                              QStringLiteral("SUMIFS"),
                                              QStringLiteral("ROUND"),
                                              QStringLiteral("IFERROR"),
                                              QStringLiteral("NOPE")};
        const int choice = int(rng.bounded(depth > 3 ? 2 : 5));
        switch (choice) {
        case 0:
        case 1:
            return atoms[rng.bounded(int(atoms.size()))];
        case 2:
            return randomFormula(rng, depth + 1) + ops[rng.bounded(int(ops.size()))] + randomFormula(rng, depth + 1);
        case 3:
            return u'(' + randomFormula(rng, depth + 1) + u')';
        default: {
            QStringList args;
            const int n = int(rng.bounded(5));
            for (int i = 0; i < n; ++i) {
                args.append(rng.bounded(6) == 0 ? QString() : randomFormula(rng, depth + 1));
            }
            return functions[rng.bounded(int(functions.size()))] + u'(' + args.join(u',') + u')';
        }
        }
    }

private Q_SLOTS:
    void formulaGarbage()
    {
        // Random byte soup and random well-formed-ish formulas: never crash or hang.
        QRandomGenerator rng(4242);
        Workbook wb;
        Sheet *s = wb.appendSheet(QStringLiteral("Sheet1"));
        wb.appendSheet(QStringLiteral("Sheet2"));
        wb.appendSheet(QStringLiteral("S 3"));
        static const QString alphabet = QStringLiteral("AB1$:!'\"(),;{}+-*/^&=<>%#.E ~SUMIF?xyz09");
        for (int i = 0; i < 3000; ++i) {
            QString f;
            if (i % 2) {
                const int len = int(rng.bounded(40));
                for (int k = 0; k < len; ++k) {
                    f += alphabet[rng.bounded(int(alphabet.size()))];
                }
            } else {
                f = randomFormula(rng);
            }
            Formula::parse(f);
            Cell c;
            c.formula = f;
            s->setCell(int(rng.bounded(20)), int(rng.bounded(5)), c);
        }
        wb.recalculate(); // includes accidental cycles
        QVERIFY(true);
    }

    void undoRedoConsistency_data()
    {
        QTest::addColumn<quint32>("seed");
        // Fixed seeds keep failures reproducible; KOLUMN_STRESS_SEED adds one more.
        for (quint32 seed : {20261201u, 1u, 7u, 1234u, 99991u}) {
            QTest::addRow("seed %u", seed) << seed;
        }
        if (const quint32 extra = qEnvironmentVariableIntValue("KOLUMN_STRESS_SEED")) {
            QTest::addRow("env seed %u", extra) << extra;
        }
    }

    void undoRedoConsistency()
    {
        QFETCH(quint32, seed);
        QRandomGenerator rng(seed);
        Workbook wb;
        Sheet *first = wb.appendSheet(QStringLiteral("Sheet1"));
        wb.appendSheet(QStringLiteral("Sheet2"));
        wb.recalculate();
        // Some initial content.
        for (int r = 0; r < 15; ++r) {
            wb.setCellInput(first, r, 0, QString::number(r + 1));
            wb.setCellInput(first, r, 1, QStringLiteral("=A%1*2").arg(r + 1));
        }
        wb.undoStack()->clear();
        const QString initial = snapshot(wb);

        const int operations = 1500;
        for (int i = 0; i < operations; ++i) {
            Sheet *s = wb.sheet(int(rng.bounded(wb.sheetCount())));
            const int r = int(rng.bounded(30));
            const int c = int(rng.bounded(8));
            switch (rng.bounded(14)) {
            case 0:
            case 1:
            case 2:
                wb.setCellInput(s, r, c, QString::number(rng.bounded(1000)));
                break;
            case 3:
                wb.setCellInput(s, r, c, u'=' + randomFormula(rng));
                break;
            case 4:
                wb.modifyFormat(
                    s,
                    {CellRange(r, c, r + int(rng.bounded(4)), c + int(rng.bounded(3)))},
                    [&rng](CellFormat &f) {
                        f.bold = !f.bold;
                        f.fillColor = rng.bounded(2) ? QColor(Qt::yellow) : QColor();
                        f.numberFormat = rng.bounded(2) ? QStringLiteral("0.00") : QStringLiteral("General");
                    },
                    QStringLiteral("fmt"));
                break;
            case 5:
                wb.insertRows(s, r, 1 + int(rng.bounded(3)));
                break;
            case 6:
                wb.removeRows(s, r, 1 + int(rng.bounded(3)));
                break;
            case 7:
                wb.insertColumns(s, c, 1 + int(rng.bounded(2)));
                break;
            case 8:
                wb.removeColumns(s, c, 1 + int(rng.bounded(2)));
                break;
            case 9:
                wb.sortRange(s, CellRange(0, 0, 20, 3), int(rng.bounded(4)), rng.bounded(2), rng.bounded(2));
                break;
            case 10:
                if (rng.bounded(2)) {
                    wb.mergeCells(s, CellRange(r, c, r + 1, c + 1), rng.bounded(2));
                } else {
                    wb.unmergeCells(s, CellRange(r, c, r + 2, c + 2));
                }
                break;
            case 11:
                wb.setColumnWidths(s, {c}, 20.0 + rng.bounded(100));
                break;
            case 12:
                if (rng.bounded(3) == 0 && wb.sheetCount() > 1) {
                    wb.removeSheet(s);
                } else if (rng.bounded(2)) {
                    wb.insertSheet(int(rng.bounded(wb.sheetCount() + 1)));
                } else {
                    wb.renameSheet(s, QStringLiteral("R%1").arg(i));
                }
                break;
            default:
                wb.clearCells(s, {CellRange(r, c, r + 3, c + 3)}, Workbook::ClearMode(rng.bounded(3)));
                break;
            }
        }
        const QString final = snapshot(wb);
        const int steps = wb.undoStack()->count();
        QVERIFY(steps > 100);

        while (wb.undoStack()->canUndo()) {
            wb.undoStack()->undo();
        }
        QCOMPARE(snapshot(wb), initial);
        while (wb.undoStack()->canRedo()) {
            wb.undoStack()->redo();
        }
        QCOMPARE(snapshot(wb), final);
        // Incremental recalculation must agree with a full recalculation.
        wb.recalculate();
        QCOMPARE(snapshot(wb), final);
    }
};

QTEST_GUILESS_MAIN(StressTest)
#include "stresstest.moc"
