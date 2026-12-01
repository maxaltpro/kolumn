/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/workbook.h"
#include "gui/backstage.h"
#include "gui/document.h"
#include "gui/mainwindow.h"
#include "gui/ribbon/ribbon.h"
#include "gui/sheetmodel.h"
#include "gui/sheetview.h"

#include <KActionCollection>
#include <KCommandBar>
#include <KLocalizedString>

#include <QApplication>
#include <QClipboard>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QInputDialog>
#include <QLineEdit>
#include <QPushButton>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTabBar>
#include <QTest>
#include <QTimer>
#include <QToolButton>
#include <QUndoStack>

/**
 * Exercises the commands of the main window end to end (also run under
 * sanitizers). Modal dialogs are answered automatically.
 */
class CommandsTest : public QObject
{
    Q_OBJECT

private:
    MainWindow *m_window = nullptr;
    SheetView *m_view = nullptr;

    Workbook *workbook() const
    {
        return m_window->document()->workbook();
    }
    Sheet *sheet() const
    {
        return m_view->sheet();
    }
    QAction *action(const char *name) const
    {
        QAction *a = m_window->actionCollection()->action(QString::fromLatin1(name));
        if (!a) {
            qWarning("missing action %s", name);
        }
        return a;
    }
    void input(int row, int column, const QString &text)
    {
        workbook()->setCellInput(sheet(), row, column, text);
    }
    QString text(int row, int column) const
    {
        return workbook()->cellValue(sheet(), row, column).toText();
    }

    /// Answers the next modal dialog: clicks the button whose text contains @p button
    /// (or accepts), optionally typing @p inputText into an input dialog first.
    void answerNextDialog(const QString &button = QString(), const QString &inputText = QString())
    {
        auto *timer = new QTimer(this);
        timer->setInterval(20);
        connect(timer, &QTimer::timeout, this, [timer, button, inputText] {
            QWidget *modal = QApplication::activeModalWidget();
            if (!modal) {
                return;
            }
            timer->stop();
            timer->deleteLater();
            if (auto *in = qobject_cast<QInputDialog *>(modal); in && !inputText.isEmpty()) {
                in->setTextValue(inputText);
            }
            if (!button.isEmpty()) {
                for (QPushButton *b : modal->findChildren<QPushButton *>()) {
                    if (b->text().remove(u'&').contains(button, Qt::CaseInsensitive)) {
                        b->click();
                        return;
                    }
                }
            }
            if (auto *dialog = qobject_cast<QDialog *>(modal)) {
                dialog->accept();
            }
        });
        timer->start();
    }

private Q_SLOTS:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        KLocalizedString::setApplicationDomain("kolumn");
        m_window = new MainWindow;
        m_window->newDocument();
        m_window->show();
        QVERIFY(QTest::qWaitForWindowExposed(m_window));
        m_view = m_window->findChild<SheetView *>();
        QVERIFY(m_view);
    }

    void sheets()
    {
        input(0, 0, QStringLiteral("keep"));
        action("insert_sheet")->trigger();
        QCOMPARE(workbook()->sheetCount(), 2);
        QCOMPARE(workbook()->indexOf(sheet()), 0); // inserted before, and now current
        Sheet *inserted = sheet();
        action("hide_sheet")->trigger();
        QVERIFY(inserted->isHidden());
        QVERIFY(sheet() != inserted); // switched away from the hidden sheet
        answerNextDialog(); // choose the (only) hidden sheet
        action("unhide_sheet")->trigger();
        QVERIFY(!inserted->isHidden());
        // Deleting a sheet with content asks first.
        m_window->findChild<SheetView *>()->setFocus();
        Sheet *other = workbook()->sheet(1);
        QCOMPARE(other->cell(0, 0)->value.asText(), QStringLiteral("keep"));
        action("delete_sheet")->trigger(); // current is the empty inserted sheet: no question
        QCOMPARE(workbook()->sheetCount(), 1);
        action("edit_undo")->trigger();
        QCOMPARE(workbook()->sheetCount(), 2);
        action("edit_undo")->trigger(); // unhide
        action("edit_undo")->trigger(); // hide
        action("edit_undo")->trigger(); // insert
        QCOMPARE(workbook()->sheetCount(), 1);
    }

    void autoFillSeries()
    {
        input(0, 2, QStringLiteral("1"));
        input(1, 2, QStringLiteral("3"));
        Q_EMIT m_view->autoFillRequested(CellRange(0, 2, 1, 2), CellRange(0, 2, 4, 2));
        QCOMPARE(text(4, 2), QStringLiteral("9"));
        input(0, 3, QStringLiteral("Item 7"));
        Q_EMIT m_view->autoFillRequested(CellRange(0, 3, 0, 3), CellRange(0, 3, 2, 3));
        QCOMPARE(text(2, 3), QStringLiteral("Item 9"));
        input(0, 4, QLocale().dayName(1, QLocale::LongFormat));
        Q_EMIT m_view->autoFillRequested(CellRange(0, 4, 0, 4), CellRange(0, 4, 0, 6));
        QCOMPARE(text(0, 6), QLocale().dayName(3, QLocale::LongFormat));
        input(0, 7, QStringLiteral("=C1*2"));
        Q_EMIT m_view->autoFillRequested(CellRange(0, 7, 0, 7), CellRange(0, 7, 3, 7));
        QCOMPARE(sheet()->cell(3, 7)->formula, QStringLiteral("C4*2"));
    }

    void fillDownAndPasteSpecial()
    {
        input(10, 0, QStringLiteral("=ROW()"));
        m_view->selectRange(CellRange(10, 0, 13, 0));
        action("edit_fill_down")->trigger();
        QCOMPARE(text(13, 0), QStringLiteral("14"));

        m_view->selectRange(CellRange(10, 0, 11, 0));
        action("edit_copy")->trigger();
        m_view->setCurrentCell({10, 2});
        action("edit_paste_values")->trigger();
        QVERIFY(!sheet()->cell(10, 2)->hasFormula());
        QCOMPARE(text(10, 2), QStringLiteral("11"));
        m_view->setCurrentCell({20, 0});
        action("edit_paste_transpose")->trigger();
        QCOMPARE(sheet()->cell(20, 1)->formula, QStringLiteral("ROW()"));
    }

    void cutPasteMoves()
    {
        input(30, 0, QStringLiteral("move me"));
        m_view->setCurrentCell({30, 0});
        action("edit_cut")->trigger();
        m_view->setCurrentCell({31, 1});
        action("edit_paste")->trigger();
        QVERIFY(!sheet()->cell(30, 0) || !sheet()->cell(30, 0)->hasContent());
        QCOMPARE(text(31, 1), QStringLiteral("move me"));
    }

    void mergeAndSort()
    {
        input(40, 0, QStringLiteral("Title"));
        m_view->selectRange(CellRange(40, 0, 40, 3));
        action("format_merge_center")->trigger();
        QCOMPARE(sheet()->mergeAt(40, 2), CellRange(40, 0, 40, 3));
        QCOMPARE(workbook()->cellFormat(sheet(), 40, 0).horizontalAlignment, CellFormat::HorizontalAlignment::Center);
        action("format_unmerge")->trigger();
        QVERIFY(!sheet()->mergeAt(40, 2).isValid());

        input(50, 0, QStringLiteral("pear"));
        input(51, 0, QStringLiteral("apple"));
        input(52, 0, QStringLiteral("fig"));
        m_view->selectRange(CellRange(50, 0, 52, 0));
        action("sort_ascending")->trigger();
        QCOMPARE(text(50, 0), QStringLiteral("apple"));
        QCOMPARE(text(52, 0), QStringLiteral("pear"));
        action("sort_descending")->trigger();
        QCOMPARE(text(50, 0), QStringLiteral("pear"));
    }

    void formattingCommands()
    {
        m_view->selectRange(CellRange(60, 0, 61, 1));
        action("format_border_all")->trigger();
        QCOMPARE(workbook()->cellFormat(sheet(), 61, 1).bottomBorder.style, CellBorder::Style::Thin);
        action("format_border_none")->trigger();
        QVERIFY(!workbook()->cellFormat(sheet(), 61, 1).hasBorders());
        action("cell_style_good")->trigger();
        QCOMPARE(workbook()->cellFormat(sheet(), 60, 0).fillColor, QColor(0xC6EFCE));
        action("format_wrap")->trigger();
        QVERIFY(workbook()->cellFormat(sheet(), 60, 0).wrapText);
        action("format_decimal_more")->trigger();
        QCOMPARE(workbook()->cellFormat(sheet(), 60, 0).numberFormat, QStringLiteral("0.0"));
        action("format_indent_more")->trigger();
        QCOMPARE(workbook()->cellFormat(sheet(), 60, 0).indent, 1);
        action("format_font_grow")->trigger();
        QVERIFY(workbook()->cellFormat(sheet(), 60, 0).fontSize > 0);
        // Format Cells accepted without changes: nothing breaks, no undo step.
        const int steps = workbook()->undoStack()->count();
        answerNextDialog(QStringLiteral("OK"));
        action("format_cells")->trigger();
        QCOMPARE(workbook()->undoStack()->count(), steps);
    }

    void hideAndZoom()
    {
        m_view->selectRange(CellRange(70, 0, 71, SheetLimits::MaxColumns - 1));
        action("hide_rows")->trigger();
        QVERIFY(sheet()->isRowHidden(70) && sheet()->isRowHidden(71));
        action("unhide_rows")->trigger();
        QVERIFY(!sheet()->isRowHidden(70));
        action("view_zoom_in")->trigger();
        QCOMPARE(m_view->zoom(), 110);
        action("view_actual_size")->trigger();
        QCOMPARE(m_view->zoom(), 100);
        action("show_formulas")->trigger();
        QVERIFY(m_view->sheetModel()->showFormulas());
        action("show_formulas")->trigger();
    }

    void findAndReplace()
    {
        input(80, 0, QStringLiteral("needle one"));
        input(81, 1, QStringLiteral("needle two"));
        m_view->setCurrentCell({0, 0});
        action("edit_find")->trigger();
        QDialog *dialog = m_window->findChild<QDialog *>(QString(), Qt::FindDirectChildrenOnly);
        QLineEdit *field = nullptr;
        for (QDialog *d : m_window->findChildren<QDialog *>()) {
            if (d->windowTitle().contains(QLatin1String("Find"))) {
                dialog = d;
            }
        }
        QVERIFY(dialog && dialog->isVisible());
        field = dialog->findChildren<QLineEdit *>().first();
        field->setText(QStringLiteral("needle*"));
        action("edit_find_next")->trigger();
        QCOMPARE(m_view->currentCell(), CellPosition(80, 0));
        action("edit_find_next")->trigger();
        QCOMPARE(m_view->currentCell(), CellPosition(81, 1));
        // Replace All from the Replace tab.
        action("edit_replace")->trigger();
        dialog->findChildren<QLineEdit *>().at(1)->setText(QStringLiteral("pin"));
        for (QPushButton *b : dialog->findChildren<QPushButton *>()) {
            if (b->text().remove(u'&') == QLatin1String("Replace All")) {
                b->click();
            }
        }
        QCOMPARE(text(80, 0), QStringLiteral("pin"));
        QCOMPARE(text(81, 1), QStringLiteral("pin"));
        dialog->close();
    }

    void insertFunctionDialog()
    {
        m_view->setCurrentCell({90, 0});
        answerNextDialog(QStringLiteral("OK"));
        action("insert_function")->trigger();
        QVERIFY(m_view->activeEditor());
        QVERIFY(m_view->activeEditor()->text().startsWith(u'='));
        QVERIFY(m_view->activeEditor()->text().endsWith(QLatin1String("()")));
        m_view->cancelEditing();
    }

    void autoSumBlock()
    {
        input(100, 0, QStringLiteral("2"));
        input(101, 0, QStringLiteral("3"));
        input(100, 1, QStringLiteral("4"));
        input(101, 1, QStringLiteral("5"));
        m_view->selectRange(CellRange(100, 0, 101, 1));
        action("autosum")->trigger();
        QCOMPARE(text(102, 0), QStringLiteral("5"));
        QCOMPARE(text(102, 1), QStringLiteral("9"));
    }

    void windowChrome()
    {
        // File (backstage) view opens and closes.
        auto *ribbon = m_window->findChild<Ribbon *>();
        QVERIFY(ribbon);
        auto *ribbonTabs = ribbon->findChild<QTabBar *>(QString(), Qt::FindDirectChildrenOnly);
        QTest::mouseClick(ribbonTabs, Qt::LeftButton, {}, ribbonTabs->tabRect(Ribbon::FileTab).center());
        auto *backstage = m_window->findChild<Backstage *>();
        QTRY_VERIFY(backstage->isVisible());
        QTest::keyClick(backstage, Qt::Key_Escape);
        QTRY_VERIFY(!backstage->isVisible());

        // Ribbon collapse toggle.
        action("view_collapse_ribbon")->trigger();
        QVERIFY(ribbon->isCollapsed());
        action("view_collapse_ribbon")->trigger();
        QVERIFY(!ribbon->isCollapsed());

        // Accessibility pane.
        action("check_accessibility")->trigger();
        QDockWidget *dock = m_window->findChild<QDockWidget *>(QStringLiteral("accessibilityDock"));
        QVERIFY(dock && dock->isVisible());
        dock->close();

        // Command search (KCommandBar).
        action("command_search")->trigger();
        auto *bar = m_window->findChild<KCommandBar *>();
        QVERIFY(bar);
        bar->close();

        // Options dialog (non-modal KConfigDialog).
        action("options_configure")->trigger();
        QDialog *options = nullptr;
        for (QDialog *d : m_window->findChildren<QDialog *>()) {
            if (d->objectName() == QLatin1String("settings")) {
                options = d;
            }
        }
        QVERIFY(options);
        options->reject();
    }

    void undoEverything()
    {
        // Every command above undoes cleanly back to an empty workbook.
        while (workbook()->undoStack()->canUndo()) {
            workbook()->undoStack()->undo();
        }
        QCOMPARE(workbook()->sheetCount(), 1);
        for (auto it = sheet()->cells().cbegin(); it != sheet()->cells().cend(); ++it) {
            QVERIFY2(!it.value().hasContent(), qPrintable(Sheet::positionFromKey(it.key()).toString()));
        }
    }

    void cleanupTestCase()
    {
        workbook()->undoStack()->setClean();
        m_window->close();
    }
};

QTEST_MAIN(CommandsTest)
#include "commandstest.moc"
