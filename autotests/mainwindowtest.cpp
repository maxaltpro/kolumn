/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "gui/mainwindow.h"
#include "core/workbook.h"
#include "gui/backstage.h"
#include "gui/dialogs/settingsdialog.h"
#include "gui/document.h"
#include "gui/frozenview.h"
#include "gui/ribbon/ribbon.h"
#include "gui/sheetview.h"
#include "io/documentio.h"
#include "kolumnsettings.h"

#include <KActionCollection>
#include <KLocalizedString>

#include <KPageWidget>
#include <QApplication>
#include <QBuffer>
#include <QFile>

#include <QHeaderView>
#include <QListView>
#include <QListWidget>
#include <QScrollBar>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QToolButton>
#include <QUndoStack>

/**
 * Drives a real main window with simulated keyboard input.
 */
class MainWindowTest : public QObject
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
        return workbook()->sheet(0);
    }
    void type(const QString &text)
    {
        for (const QChar ch : text) {
            QTest::keyClicks(QApplication::focusWidget(), QString(ch));
        }
    }
    void key(int k, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        QTest::keyClick(QApplication::focusWidget(), Qt::Key(k), modifiers);
    }
    QAction *action(const char *name) const
    {
        return m_window->actionCollection()->action(QString::fromLatin1(name));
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
        m_window->activateWindow();
        m_view->setFocus();
        QTRY_VERIFY(m_view->hasFocus());
    }

    void typingAndEnter()
    {
        m_view->setCurrentCell({0, 0});
        type(QStringLiteral("10"));
        key(Qt::Key_Return);
        type(QStringLiteral("20"));
        key(Qt::Key_Return);
        type(QStringLiteral("=a1+A2"));
        key(Qt::Key_Return);
        QCOMPARE(workbook()->cellValue(sheet(), 0, 0).asNumber(), 10.0);
        QCOMPARE(workbook()->cellValue(sheet(), 2, 0).asNumber(), 30.0);
        QCOMPARE(sheet()->cell(2, 0)->formula, QStringLiteral("A1+A2"));
        QCOMPARE(m_view->currentCell(), CellPosition(3, 0)); // Enter moves down
        QVERIFY(m_window->document()->isModified());
    }

    void tabMovesRight()
    {
        m_view->setCurrentCell({5, 0});
        type(QStringLiteral("x"));
        key(Qt::Key_Tab);
        QCOMPARE(m_view->currentCell(), CellPosition(5, 1));
        QCOMPARE(sheet()->cell(5, 0)->value.asText(), QStringLiteral("x"));
    }

    void undoRedo()
    {
        action("edit_undo")->trigger();
        QVERIFY(!sheet()->cell(5, 0));
        action("edit_redo")->trigger();
        QCOMPARE(sheet()->cell(5, 0)->value.asText(), QStringLiteral("x"));
        action("edit_undo")->trigger();
    }

    void autoSum()
    {
        m_view->setCurrentCell({2, 0});
        key(Qt::Key_Delete);
        QVERIFY(!sheet()->cell(2, 0) || !sheet()->cell(2, 0)->hasContent());
        action("autosum")->trigger();
        QVERIFY(m_view->activeEditor());
        QCOMPARE(m_view->activeEditor()->text(), QStringLiteral("=SUM(A1:A2)"));
        key(Qt::Key_Return);
        QCOMPARE(workbook()->cellValue(sheet(), 2, 0).asNumber(), 30.0);
    }

    void boldAndFormat()
    {
        m_view->setCurrentCell({0, 0});
        action("format_bold")->trigger();
        QVERIFY(workbook()->cellFormat(sheet(), 0, 0).bold);
        QVERIFY(action("format_bold")->isChecked());
        action("format_number_percent")->trigger();
        QCOMPARE(workbook()->cellFormat(sheet(), 0, 0).numberFormat, QStringLiteral("0%"));
    }

    void ctrlArrowJumps()
    {
        m_view->setCurrentCell({0, 0});
        key(Qt::Key_Down, Qt::ControlModifier);
        QCOMPARE(m_view->currentCell(), CellPosition(2, 0)); // end of the data block
        key(Qt::Key_Down, Qt::ControlModifier);
        QCOMPARE(m_view->currentCell(), CellPosition(SheetLimits::MaxRows - 1, 0)); // grid edge
        key(Qt::Key_Home, Qt::ControlModifier);
        QCOMPARE(m_view->currentCell(), CellPosition(0, 0));
    }

    void copyPasteShiftsReferences()
    {
        m_view->setCurrentCell({0, 1});
        type(QStringLiteral("1"));
        key(Qt::Key_Return);
        type(QStringLiteral("2"));
        key(Qt::Key_Return);
        m_view->setCurrentCell({2, 0});
        action("edit_copy")->trigger();
        m_view->setCurrentCell({2, 1});
        action("edit_paste")->trigger();
        QCOMPARE(sheet()->cell(2, 1)->formula, QStringLiteral("SUM(B1:B2)"));
        QCOMPARE(workbook()->cellValue(sheet(), 2, 1).asNumber(), 3.0);
    }

    void insertRowAdjustsFormulas()
    {
        m_view->setCurrentCell({1, 0});
        action("insert_rows")->trigger();
        QCOMPARE(sheet()->cell(3, 0)->formula, QStringLiteral("SUM(A1:A3)"));
        QCOMPARE(workbook()->cellValue(sheet(), 3, 0).asNumber(), 30.0);
        action("edit_undo")->trigger();
        QCOMPARE(sheet()->cell(2, 0)->formula, QStringLiteral("SUM(A1:A2)"));
    }

    void escapeCancelsEditing()
    {
        m_view->setCurrentCell({0, 1});
        type(QStringLiteral("999"));
        key(Qt::Key_Escape);
        QCOMPARE(workbook()->cellValue(sheet(), 0, 1).asNumber(), 1.0);
    }

    void freezePanes()
    {
        m_view->setCurrentCell({0, 0});
        action("freeze_top_row")->trigger();
        QCOMPARE(sheet()->frozenRows(), 1);
        QList<FrozenView *> overlays = m_view->findChildren<FrozenView *>();
        QCOMPARE(overlays.size(), 1);
        FrozenView *top = overlays.first();
        QCOMPARE(top->region(), FrozenView::Region::Top);
        QCOMPARE(action("freeze_panes")->text(), QStringLiteral("Unfreeze Panes"));

        // Jumping far down scrolls the grid but not the frozen row, and the target isn't hidden underneath.
        m_view->setCurrentCell({500, 3});
        QTRY_VERIFY(m_view->verticalScrollBar()->value() > 0);
        QCOMPARE(top->verticalScrollBar()->value(), 0);
        const int frozenHeight = m_view->verticalHeader()->sectionPosition(1);
        QVERIFY(m_view->rowViewportPosition(500) >= frozenHeight);

        // Horizontal scrolling moves the frozen row along.
        m_view->setCurrentCell({500, 60});
        QTRY_COMPARE(top->horizontalScrollBar()->value(), m_view->horizontalScrollBar()->value());

        // Editing a frozen cell while scrolled: no jump, value stored.
        const int scrolled = m_view->verticalScrollBar()->value();
        m_view->setCurrentCell({0, 60});
        QCOMPARE(m_view->verticalScrollBar()->value(), scrolled);
        type(QStringLiteral("Header"));
        QVERIFY(m_view->activeEditor());
        QCOMPARE(m_view->activeEditor()->parentWidget()->parentWidget(), top); // edited in the overlay
        key(Qt::Key_Return);
        QCOMPARE(sheet()->cell(0, 60)->value.asText(), QStringLiteral("Header"));
        QCOMPARE(m_view->currentCell(), CellPosition(1, 60));

        // Both rows and columns: three overlays.
        m_view->setCurrentCell({2, 1});
        action("freeze_panes")->trigger(); // unfreeze
        QCOMPARE(sheet()->frozenRows(), 0);
        QTRY_COMPARE(m_view->findChildren<FrozenView *>().size(), 0);
        action("freeze_panes")->trigger(); // freeze at B3
        QCOMPARE(sheet()->frozenRows(), 2);
        QCOMPARE(sheet()->frozenColumns(), 1);
        QCOMPARE(m_view->findChildren<FrozenView *>().size(), 3);

        action("edit_undo")->trigger();
        QCOMPARE(sheet()->frozenRows(), 0);
        QTRY_COMPARE(m_view->findChildren<FrozenView *>().size(), 0);
        m_view->scrollToTop();
        m_view->setCurrentCell({0, 0});
    }

    void saveAndReload()
    {
        QTemporaryDir dir;
        const QUrl url = QUrl::fromLocalFile(dir.filePath(QStringLiteral("test.xlsx")));
        QSignalSpy spy(m_window->document(), &Document::saveFinished);
        m_window->document()->save(url, DocumentIO::Format::Xlsx);
        QCOMPARE(spy.count(), 1);
        QVERIFY(spy.first().first().toBool());
        QVERIFY(!m_window->document()->isModified());

        QFile file(url.toLocalFile());
        QVERIFY(file.open(QIODevice::ReadOnly));
        Workbook loaded;
        QVERIFY(DocumentIO::load(&file, DocumentIO::Format::Xlsx, &loaded).success);
        QCOMPARE(loaded.cellValue(loaded.sheet(0), 2, 1).asNumber(), 3.0);
        QVERIFY(loaded.cellFormat(loaded.sheet(0), 0, 0).bold);
    }

    void zoomButtonsStepByTen()
    {
        // The slider is too coarse to read the zoom back from (it used to stick at 110 %).
        QToolButton *zoomIn = nullptr;
        QToolButton *zoomOut = nullptr;
        for (QToolButton *b : m_window->findChildren<QToolButton *>()) {
            if (b->accessibleName() == i18nc("@action:button", "Zoom In")) {
                zoomIn = b;
            } else if (b->accessibleName() == i18nc("@action:button", "Zoom Out")) {
                zoomOut = b;
            }
        }
        QVERIFY(zoomIn && zoomOut);
        m_view->setZoom(100);
        for (int expected = 110; expected <= 400; expected += 10) {
            zoomIn->click();
            QCOMPARE(m_view->zoom(), expected);
        }
        zoomIn->click();
        QCOMPARE(m_view->zoom(), 400);
        for (int expected = 390; expected >= 10; expected -= 10) {
            zoomOut->click();
            QCOMPARE(m_view->zoom(), expected);
        }
        m_view->setZoom(100);
    }

    void authorFallsBackToAccountName()
    {
        const QString saved = KolumnSettings::userName();
        KolumnSettings::setUserName(QString());
        QVERIFY(!Document::accountName().isEmpty());
        QCOMPARE(Document::authorName(), Document::accountName());
        KolumnSettings::setUserName(QStringLiteral("  Ada Lovelace "));
        QCOMPARE(Document::authorName(), QStringLiteral("Ada Lovelace"));
        Document document;
        document.createNew();
        QCOMPARE(document.workbook()->properties().creator, QStringLiteral("Ada Lovelace"));
        KolumnSettings::setUserName(saved);
    }

    void optionsDialogShowsAllSections()
    {
        auto *dialog = new SettingsDialog(m_window);
        dialog->show();
        QVERIFY(QTest::qWaitForWindowExposed(dialog));
        auto *list = dialog->findChild<KPageWidget *>()->findChild<QListView *>(QString(), Qt::FindDirectChildrenOnly);
        QVERIFY(list);
        QCOMPARE(list->model()->rowCount(), 4);
        for (int row = 0; row < list->model()->rowCount(); ++row) {
            const QRect rect = list->visualRect(list->model()->index(row, 0));
            QVERIFY2(list->viewport()->rect().contains(rect), qPrintable(QStringLiteral("section %1 is cut off").arg(row)));
        }
        QCOMPARE(list->verticalScrollBar()->maximum(), 0);
        delete dialog;
    }

    void fileViewSidebarSlidesIn()
    {
        auto *backstage = m_window->findChild<Backstage *>();
        QListWidget *sidebar = nullptr;
        for (auto *list : backstage->findChildren<QListWidget *>()) {
            if (list->accessibleName() == i18nc("@info:whatsthis accessible name", "File menu")) {
                sidebar = list;
            }
        }
        QVERIFY(sidebar);
        QWidget *frame = sidebar->parentWidget();
        m_window->findChild<Ribbon *>()->fileButton()->click();
        QVERIFY(backstage->isVisible());
        QVERIFY(frame->width() < sidebar->width()); // starts collapsed
        QTRY_COMPARE(frame->width(), sidebar->width());
        QCOMPARE(sidebar->x(), 0);
        QCOMPARE(sidebar->width(), 180);
        QTest::keyClick(sidebar, Qt::Key_Escape);
        QTRY_VERIFY(!backstage->isVisible());
        m_view->setFocus();
    }

    void cleanupTestCase()
    {
        m_window->document()->workbook()->undoStack()->setClean();
        m_window->close();
    }
};

QTEST_MAIN(MainWindowTest)
#include "mainwindowtest.moc"
