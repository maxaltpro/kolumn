/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "gui/mainwindow.h"
#include "core/workbook.h"
#include "gui/backstage.h"
#include "gui/dialogs/settingsdialog.h"
#include "gui/dialogs/sortdialog.h"
#include "gui/document.h"
#include "gui/filterpopup.h"
#include "gui/frozenview.h"
#include "gui/ribbon/ribbon.h"
#include "gui/sheettabbar.h"
#include "gui/sheetview.h"
#include "gui/titlestrip.h"
#include "gui/welcomeview.h"
#include "io/documentio.h"
#include "kolumnsettings.h"

#include <KAboutData>
#include <KActionCollection>
#include <KConfigGroup>
#include <KLocalizedString>
#include <KSharedConfig>
#include <KStandardGuiItem>

#include <KPageWidget>
#include <QAbstractButton>
#include <QApplication>
#include <QBuffer>
#include <QComboBox>
#include <QFile>

#include <QHeaderView>
#include <QListView>
#include <QListWidget>
#include <QPointer>
#include <QPushButton>
#include <QScrollBar>
#include <QSet>
#include <QSignalSpy>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTabBar>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QToolButton>
#include <QUndoStack>
#include <QWheelEvent>

// Clicks the ribbon's File tab, as a user would.
static void clickFileTab(QWidget *window)
{
    auto *tabs = window->findChild<Ribbon *>()->findChild<QTabBar *>(QString(), Qt::FindDirectChildrenOnly);
    QTest::mouseClick(tabs, Qt::LeftButton, {}, tabs->tabRect(Ribbon::FileTab).center());
}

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
    // Presses @p buttonText in the "Save Changes" question once it shows (it's modal).
    void answerSaveQuestion(const QString &buttonText, bool *answered)
    {
        auto *poll = new QTimer(this);
        poll->setInterval(20);
        connect(poll, &QTimer::timeout, this, [poll, buttonText, answered] {
            for (QWidget *w : QApplication::topLevelWidgets()) {
                if (!w->isVisible() || w->windowTitle() != i18nc("@title:window", "Save Changes")) {
                    continue;
                }
                for (auto *button : w->findChildren<QPushButton *>()) {
                    if (button->text().remove(u'&') == QString(buttonText).remove(u'&')) {
                        *answered = true;
                        poll->deleteLater();
                        poll->stop();
                        button->click();
                        return;
                    }
                }
            }
        });
        poll->start();
    }

    static void clickNewWorkbook(QWidget *welcome)
    {
        for (auto *button : welcome->findChildren<QPushButton *>()) {
            if (button->text() == i18nc("@action:button", "New Workbook")) {
                button->click();
                return;
            }
        }
        QFAIL("no New Workbook button");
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

    void fileViewSidebarSlides()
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
        clickFileTab(m_window);
        QVERIFY(backstage->isVisible());
        QVERIFY(frame->width() < sidebar->width()); // starts collapsed
        QTRY_COMPARE(frame->width(), sidebar->width());
        QCOMPARE(sidebar->x(), 0);
        QCOMPARE(sidebar->width(), 180);

        // Closing slides out first, then switches back to the workbook.
        QTest::keyClick(sidebar, Qt::Key_Escape);
        QVERIFY(backstage->isVisible());
        QTRY_VERIFY(frame->width() < sidebar->width());
        QTRY_VERIFY(!backstage->isVisible());
        QVERIFY(m_view->isVisible());

        // Changing one's mind halfway turns the animation around, in both directions.
        clickFileTab(m_window);
        QTRY_VERIFY(frame->width() > 0);
        QTest::keyClick(sidebar, Qt::Key_Escape);
        clickFileTab(m_window);
        QTRY_COMPARE(frame->width(), sidebar->width());
        QVERIFY(backstage->isVisible());
        QTest::keyClick(sidebar, Qt::Key_Escape);
        QTRY_VERIFY(!backstage->isVisible());

        // Plasma's "Instant" animation speed: no sliding either way.
        KConfigGroup kde = KSharedConfig::openConfig(QStringLiteral("kdeglobals"), KConfig::NoGlobals)->group(QStringLiteral("KDE"));
        kde.writeEntry("AnimationDurationFactor", 0.0);
        kde.sync();
        clickFileTab(m_window);
        QCOMPARE(frame->width(), sidebar->width());
        QTest::keyClick(sidebar, Qt::Key_Escape);
        QVERIFY(!backstage->isVisible());
        kde.deleteEntry("AnimationDurationFactor");
        kde.sync();
        m_view->setFocus();
    }

    void welcomePage()
    {
        // Two recent workbooks, one of them real, as left behind by an earlier session.
        QTemporaryDir dir;
        const QUrl real = QUrl::fromLocalFile(dir.filePath(QStringLiteral("budget.xlsx")));
        {
            Document source; // not one of the windows' documents: those would just be switched to
            source.createNew();
            source.save(real, DocumentIO::Format::Xlsx);
        }
        const QUrl missing = QUrl::fromLocalFile(dir.filePath(QStringLiteral("gone.ods")));
        KConfigGroup recent = KSharedConfig::openConfig()->group(QStringLiteral("Recent Files"));
        recent.deleteGroup();
        recent.writePathEntry("File1", missing.toLocalFile());
        recent.writePathEntry("File2", real.toLocalFile());
        recent.sync();

        auto *window = new MainWindow;
        window->newDocument();
        window->resize(1000, 700);
        window->show();
        window->showStartScreen();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        auto *welcome = window->findChild<WelcomeView *>();
        QVERIFY(welcome && welcome->isVisible());
        QVERIFY(!window->findChild<SheetView *>()->isVisible());
        // No title strip on the welcome page; it comes back with the workbook.
        auto *strip = window->findChild<TitleStrip *>();
        QVERIFY(!strip->isVisible());
        clickNewWorkbook(welcome);
        QTRY_VERIFY(strip->isVisible());
        window->showStartScreen();
        QVERIFY(!strip->isVisible());
        auto *list = welcome->findChild<QListView *>();
        QCOMPARE(list->model()->rowCount(), 2);
        QSet<QString> names;
        for (int row = 0; row < 2; ++row) {
            names.insert(list->model()->index(row, 0).data().toString());
        }
        QCOMPARE(names, (QSet<QString>{QStringLiteral("budget.xlsx"), QStringLiteral("gone.ods")}));
        if (qEnvironmentVariableIsSet("WELCOME_SCREENSHOT")) {
            // With the application's own identity, as main() sets it.
            KAboutData about(QStringLiteral("kolumn"),
                             QStringLiteral("Kolumn"),
                             QStringLiteral("0"),
                             QStringLiteral("Spreadsheet editor for KDE Plasma"),
                             KAboutLicense::GPL_V3);
            about.setDesktopFileName(QStringLiteral("pro.maxalt.kolumn"));
            KAboutData::setApplicationData(about);
            auto *shot = new MainWindow;
            shot->newDocument();
            shot->resize(1000, 700);
            shot->show();
            shot->showStartScreen();
            QVERIFY(QTest::qWaitForWindowExposed(shot));
            shot->grab().save(qEnvironmentVariable("WELCOME_SCREENSHOT"));
            delete shot;
        }

        // Opening a recent workbook replaces the untouched blank one.
        for (int row = 0; row < 2; ++row) {
            const QModelIndex index = list->model()->index(row, 0);
            if (index.data().toString() == u"budget.xlsx") {
                Q_EMIT list->activated(index);
            }
        }
        QTRY_COMPARE(window->document()->url(), real);
        QVERIFY(!welcome->isVisible());
        delete window;

        // New Workbook and the close button both lead to the blank workbook.
        for (const QString &button : {i18nc("@action:button", "New Workbook"), i18nc("@info:tooltip", "Close Welcome Page")}) {
            auto *w = new MainWindow;
            w->newDocument();
            w->show();
            w->showStartScreen();
            QPushButton *target = nullptr;
            for (auto *b : w->findChild<WelcomeView *>()->findChildren<QPushButton *>()) {
                if (b->text() == button || b->toolTip() == button) {
                    target = b;
                }
            }
            QVERIFY2(target, qPrintable(button));
            target->click();
            QVERIFY(w->findChild<SheetView *>()->isVisible());
            QVERIFY(w->document()->isUntitled());
            delete w;
        }
        recent.deleteGroup();
        recent.sync();
    }

    void fileLooksLikeATab()
    {
        // File is a real tab (so it looks like the others), with a separator before Home.
        auto *ribbon = m_window->findChild<Ribbon *>();
        auto *tabs = ribbon->findChild<QTabBar *>(QString(), Qt::FindDirectChildrenOnly);
        QVERIFY(tabs && tabs->count() > 2);
        QCOMPARE(tabs->tabText(Ribbon::FileTab), i18nc("@action:button ribbon file tab", "&File"));
        QVERIFY(!tabs->tabButton(Ribbon::FileTab, QTabBar::RightSide)); // the separator is not part of File
        ribbon->setCurrentPage(0);
        QCOMPARE(tabs->currentIndex(), 1); // Home

        // Clicking it opens the File view and leaves the ribbon on its page.
        ribbon->setCurrentPage(2);
        auto *backstage = m_window->findChild<Backstage *>();
        clickFileTab(m_window);
        QTRY_VERIFY(backstage->isVisible());
        QCOMPARE(ribbon->currentPage(), 2);
        QTest::keyClick(backstage, Qt::Key_Escape);
        QTRY_VERIFY(!backstage->isVisible());

        // The gap with the separator, between File and Home, does nothing when clicked.
        QTest::mouseClick(tabs, Qt::LeftButton, {}, QPoint(tabs->tabRect(Ribbon::FileTab).right() - 1, tabs->tabRect(Ribbon::FileTab).center().y()));
        QTest::qWait(50);
        QVERIFY(!backstage->isVisible());
        QCOMPARE(ribbon->currentPage(), 2);

        // Arrow keys and the mouse wheel never select it (and don't open the File view).
        ribbon->setCurrentPage(0);
        tabs->setFocus();
        QTest::keyClick(tabs, Qt::Key_Left);
        QCOMPARE(tabs->currentIndex(), 1);
        QWheelEvent
            wheel(tabs->tabRect(1).center(), tabs->mapToGlobal(tabs->tabRect(1).center()), {}, QPoint(0, 120), Qt::NoButton, {}, Qt::NoScrollPhase, false);
        QApplication::sendEvent(tabs, &wheel);
        QCOMPARE(tabs->currentIndex(), 1);
        QVERIFY(!backstage->isVisible());
        m_view->setFocus();

        if (qEnvironmentVariableIsSet("RIBBON_SCREENSHOT")) {
            const QString path = qEnvironmentVariable("RIBBON_SCREENSHOT");
            QTest::mouseMove(m_view->viewport(), QPoint(300, 200)); // not hovering a tab
            ribbon->grab(QRect(0, 0, 520, tabs->height() + 8)).save(path);
            QTest::mouseMove(tabs, tabs->tabRect(Ribbon::FileTab).topLeft() + QPoint(12, 8));
            QTest::qWait(300);
            ribbon->grab(QRect(0, 0, 520, tabs->height() + 8)).save(QString(path).replace(QStringLiteral(".png"), QStringLiteral("-hover.png")));
            QTest::mouseMove(m_view->viewport(), QPoint(300, 200));
        }
    }

    void fileViewSidebarGap()
    {
        auto *backstage = m_window->findChild<Backstage *>();
        QListWidget *sidebar = nullptr;
        for (auto *list : backstage->findChildren<QListWidget *>()) {
            if (list->accessibleName() == i18nc("@info:whatsthis accessible name", "File menu")) {
                sidebar = list;
            }
        }
        QVERIFY(sidebar);
        m_window->resize(1000, 800);
        clickFileTab(m_window);
        backstage->showPage(Backstage::Page::Info);
        QTRY_COMPARE(sidebar->parentWidget()->width(), sidebar->width());
        auto *pages = backstage->findChild<QStackedWidget *>(QString(), Qt::FindDirectChildrenOnly);
        QVERIFY(pages);
        const int infoPage = pages->currentIndex();

        int gap = -1;
        for (int row = 0; row < sidebar->count(); ++row) {
            if (sidebar->item(row)->flags() == Qt::NoItemFlags) {
                gap = row;
            }
        }
        QVERIFY(gap >= 0);
        // Clicking the empty space between Close and Options does nothing (it used to open Home).
        const QRect gapRect = sidebar->visualItemRect(sidebar->item(gap));
        QVERIFY(gapRect.height() > 40);
        QTest::mouseClick(sidebar->viewport(), Qt::LeftButton, {}, gapRect.center());
        QCOMPARE(pages->currentIndex(), infoPage);
        QVERIFY(backstage->isVisible());

        // Nor does hovering it show anything.
        QTest::mouseMove(sidebar->viewport(), sidebar->visualItemRect(sidebar->item(0)).center());
        QTest::qWait(300);
        const QImage away = sidebar->viewport()->grab(gapRect).toImage();
        QTest::mouseMove(sidebar->viewport(), gapRect.center());
        QTest::qWait(300);
        QCOMPARE(sidebar->viewport()->grab(gapRect).toImage(), away);

        // The gap fills the sidebar, so Options sits at the bottom as in Microsoft Excel.
        const QRect options = sidebar->visualItemRect(sidebar->item(sidebar->count() - 1));
        QCOMPARE(sidebar->item(sidebar->count() - 1)->text(), i18nc("@action backstage", "Options"));
        QVERIFY2(sidebar->viewport()->height() - options.bottom() <= 2, qPrintable(QString::number(sidebar->viewport()->height() - options.bottom())));
        if (qEnvironmentVariableIsSet("SIDEBAR_SCREENSHOT")) {
            m_window->grab().save(qEnvironmentVariable("SIDEBAR_SCREENSHOT"));
        }
        QTest::keyClick(sidebar, Qt::Key_Escape);
        QTRY_VERIFY(!backstage->isVisible());
        m_view->setFocus();
    }

    void closeWithoutSaving()
    {
        // Edit, close, answer "Don't Save": the window must go away without crashing.
        QPointer<MainWindow> window = new MainWindow;
        window->newDocument();
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        auto *view = window->findChild<SheetView *>();
        view->setFocus();
        view->setCurrentCell({0, 0});
        QTest::keyClicks(view, QStringLiteral("42"));
        QTest::keyClick(QApplication::focusWidget(), Qt::Key_Return);
        QVERIFY(window->document()->isModified());

        // The "Save Changes" question is modal; press its "Don't Save" button once it shows.
        bool answered = false;
        QTimer poll;
        poll.setInterval(20);
        connect(&poll, &QTimer::timeout, this, [&answered, &poll] {
            for (QWidget *w : QApplication::topLevelWidgets()) {
                if (!w->isVisible() || w->windowTitle() != i18nc("@title:window", "Save Changes")) {
                    continue;
                }
                if (qEnvironmentVariableIsSet("SAVE_DIALOG_SCREENSHOT")) {
                    w->grab().save(qEnvironmentVariable("SAVE_DIALOG_SCREENSHOT"));
                }
                // Save is pre-selected (as in Microsoft Excel); Don't Save carries the red trash can.
                for (auto *b : w->findChildren<QPushButton *>()) {
                    const QString text = b->text().remove(u'&');
                    if (text == KStandardGuiItem::save().text().remove(u'&')) {
                        QVERIFY(b->isDefault());
                    } else if (text == KStandardGuiItem::dontSave().text().remove(u'&')) {
                        QCOMPARE(b->icon().name(), QStringLiteral("edit-delete"));
                        QVERIFY(!b->isDefault());
                    } else {
                        QVERIFY(!b->isDefault());
                    }
                }
                for (auto *button : w->findChildren<QPushButton *>()) {
                    if (button->text().remove(u'&') == KStandardGuiItem::dontSave().text().remove(u'&')) {
                        answered = true;
                        poll.stop();
                        button->click();
                        return;
                    }
                }
            }
        });
        poll.start();
        window->close();
        QVERIFY(answered);
        QTRY_VERIFY(window.isNull()); // deleted on close
        QTest::qWait(100); // let queued and posted work run on what is left
    }

    void closeKeepsKolumnRunning()
    {
        // The last window: Close asks about changes, then shows the welcome page (as in Kate).
        QCOMPARE(MainWindow::windows().size(), 1);
        m_window->activateWindow();
        m_view->setFocus();
        QTRY_VERIFY(m_view->hasFocus());
        m_view->setCurrentCell({20, 0});
        type(QStringLiteral("7"));
        key(Qt::Key_Return);
        QVERIFY(m_window->document()->isModified());
        bool answered = false;
        answerSaveQuestion(KStandardGuiItem::dontSave().text(), &answered);
        action("file_close")->trigger();
        QVERIFY(answered);
        QVERIFY(m_window->isVisible());
        auto *welcome = m_window->findChild<WelcomeView *>();
        QVERIFY(welcome->isVisible());
        QVERIFY(m_window->document()->isUntitled());
        QVERIFY(!m_window->document()->isModified());

        // Cancel keeps everything as it was.
        clickNewWorkbook(welcome);
        m_window->activateWindow(); // the offscreen platform doesn't give it back after a dialog
        QTRY_VERIFY(m_window->isActiveWindow());
        m_view->setFocus();
        QTRY_VERIFY(m_view->hasFocus());
        m_view->setCurrentCell({20, 0});
        type(QStringLiteral("8"));
        key(Qt::Key_Return);
        answered = false;
        answerSaveQuestion(KStandardGuiItem::cancel().text(), &answered);
        action("file_close")->trigger();
        QVERIFY(answered);
        QVERIFY(!welcome->isVisible());
        QVERIFY(m_window->document()->isModified());
        m_window->document()->workbook()->undoStack()->setClean();

        // Close in the File view's sidebar: the welcome page stays after the sidebar has slid out.
        clickFileTab(m_window);
        auto *backstage = m_window->findChild<Backstage *>();
        QTRY_VERIFY(backstage->isVisible());
        QListWidget *sidebar = nullptr;
        for (auto *list : backstage->findChildren<QListWidget *>()) {
            if (list->accessibleName() == i18nc("@info:whatsthis accessible name", "File menu")) {
                sidebar = list;
            }
        }
        QListWidgetItem *closeItem = sidebar->findItems(i18nc("@action backstage", "Close"), Qt::MatchExactly).value(0);
        QVERIFY(closeItem);
        QTest::mouseClick(sidebar->viewport(), Qt::LeftButton, {}, sidebar->visualItemRect(closeItem).center());
        QTRY_VERIFY(!backstage->isVisible());
        QTest::qWait(400); // past the end of the slide-out
        QVERIFY(welcome->isVisible());

        // With another window open, Close closes the window instead.
        QPointer<MainWindow> other = new MainWindow;
        other->newDocument();
        other->show();
        other->actionCollection()->action(QStringLiteral("file_close"))->trigger();
        QTRY_VERIFY(other.isNull());
        QVERIFY(m_window->isVisible());

        clickNewWorkbook(welcome); // back to the workbook
        QVERIFY(m_view->isVisible());
    }

    void sheetTabsFitTheSheets()
    {
        // One sheet takes one tab's width: "+" follows it directly, the scroll bar gets the rest.
        auto *window = new MainWindow;
        window->newDocument();
        window->resize(1000, 600);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        auto *tabBar = window->findChild<SheetTabBar *>();
        auto *tabs = tabBar->findChild<QTabBar *>();
        QCOMPARE(tabs->count(), 1);
        QCOMPARE(tabs->width(), tabs->tabRect(0).width());

        // More sheets widen it, up to the point where the tabs scroll.
        window->document()->workbook()->appendSheet(QStringLiteral("Sheet2"));
        tabBar->rebuild();
        QTRY_COMPARE(tabs->width(), tabs->tabRect(0).width() + tabs->tabRect(1).width());
        for (int i = 3; i <= 40; ++i) {
            window->document()->workbook()->appendSheet(QStringLiteral("Sheet%1").arg(i));
        }
        tabBar->rebuild();
        QTRY_VERIFY(tabBar->width() <= tabBar->maximumWidth());
        QVERIFY(tabs->width() < tabs->sizeHint().width()); // scrolling

        window->document()->workbook()->undoStack()->setClean();
        delete window;
    }

    void sheetRow()
    {
        auto *window = new MainWindow;
        window->newDocument();
        Workbook *wb = window->document()->workbook();
        wb->appendSheet(QStringLiteral("Budget 2026"));
        wb->appendSheet(QStringLiteral("Q1"));
        wb->sheet(2)->setTabColor(QColor(0x70AD47));
        auto *tabBar = window->findChild<SheetTabBar *>();
        tabBar->rebuild();
        window->resize(1000, 600);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));

        // Tabs at their full height (they used to be squeezed into the scroll bar's row).
        auto *tabs = tabBar->findChild<QTabBar *>();
        QCOMPARE(tabs->count(), 3);
        QVERIFY(tabs->height() >= tabs->sizeHint().height());
        // "+" directly after the last tab.
        auto *add = tabBar->findChild<QToolButton *>();
        const int lastTabRight = tabs->mapTo(tabBar, tabs->tabRect(2).topRight()).x();
        QVERIFY2(add->x() - lastTabRight <= 8, qPrintable(QString::number(add->x() - lastTabRight)));

        // The visible scroll bar and the grid move together.
        auto *view = window->findChild<SheetView *>();
        auto *visible = window->findChild<QScrollBar *>(QStringLiteral("sheetScrollBar"));
        QVERIFY(visible && visible->isVisible());
        QVERIFY(!view->horizontalScrollBar()->isVisible());
        visible->setValue(5);
        QCOMPARE(view->horizontalScrollBar()->value(), 5);
        view->horizontalScrollBar()->setValue(9);
        QCOMPARE(visible->value(), 9);
        QCOMPARE(visible->maximum(), view->horizontalScrollBar()->maximum());
        view->horizontalScrollBar()->setValue(0);

        if (qEnvironmentVariableIsSet("SHEETTABS_SCREENSHOT")) {
            const QPoint bottomLeft = view->mapTo(window, QPoint(0, view->height() - 70));
            window->grab(QRect(bottomLeft, QSize(window->width(), 100))).save(qEnvironmentVariable("SHEETTABS_SCREENSHOT"));
        }
        window->document()->workbook()->undoStack()->setClean();
        delete window;
    }

    void scrollRangeFollowsUsedRange()
    {
        auto *window = new MainWindow;
        window->newDocument();
        window->resize(1000, 700);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->activateWindow();
        auto *view = window->findChild<SheetView *>();
        view->setFocus();
        QTRY_VERIFY(view->hasFocus());
        QScrollBar *h = view->horizontalScrollBar();
        QScrollBar *v = view->verticalScrollBar();
        auto *visible = window->findChild<QScrollBar *>(QStringLiteral("sheetScrollBar"));
        const int fullWidth = view->horizontalHeader()->length();

        // An empty sheet scrolls about a screenful, not to column XFD (as in Microsoft Excel).
        QVERIFY(h->maximum() <= 2 * view->viewport()->width());
        QVERIFY(v->maximum() <= 2 * view->viewport()->height());
        QCOMPARE(visible->maximum(), h->maximum());

        // Data far out extends the range, and it stays after going back to A1.
        view->setCurrentCell({0, 100});
        QTest::keyClicks(view, QStringLiteral("far"));
        QTest::keyClick(QApplication::focusWidget(), Qt::Key_Return);
        view->setCurrentCell({0, 0});
        const int column100End = view->horizontalHeader()->sectionPosition(100) + view->horizontalHeader()->sectionSize(100);
        QVERIFY(h->maximum() >= column100End);
        QVERIFY(h->maximum() < fullWidth / 10);

        // The scroll bar's arrow and the wheel go on past the end.
        visible->setValue(visible->maximum());
        const int before = h->maximum();
        visible->triggerAction(QAbstractSlider::SliderSingleStepAdd);
        QVERIFY(h->maximum() > before);
        QCOMPARE(h->value(), h->maximum());
        v->setValue(v->maximum());
        const int vBefore = v->maximum();
        QWheelEvent wheel(QPointF(50, 50), view->viewport()->mapToGlobal(QPointF(50, 50)), {}, QPoint(0, -120), Qt::NoButton, {}, Qt::NoScrollPhase, false);
        QApplication::sendEvent(view->viewport(), &wheel);
        QVERIFY(v->maximum() > vBefore);
        QVERIFY(v->value() > vBefore - 1);

        // Ctrl+Right still reaches column XFD; coming back shrinks the range again.
        view->setCurrentCell({5, 0});
        QTest::keyClick(view, Qt::Key_Right, Qt::ControlModifier);
        QCOMPARE(view->currentCell().column, SheetLimits::MaxColumns - 1);
        QVERIFY(h->value() > fullWidth / 2);
        QTest::keyClick(view, Qt::Key_Home, Qt::ControlModifier);
        QCOMPARE(h->value(), 0);
        QTRY_VERIFY(h->maximum() < fullWidth / 10);

        window->document()->workbook()->undoStack()->setClean();
        delete window;
    }

    void selectAllButton()
    {
        // Microsoft Excel's Select All button where the headers meet: recognizable, and it selects the sheet.
        QAbstractButton *corner = nullptr;
        for (auto *b : m_view->findChildren<QAbstractButton *>(QString(), Qt::FindDirectChildrenOnly)) {
            corner = b;
        }
        QVERIFY(corner);
        QCOMPARE(corner->accessibleName(), i18nc("@action:button", "Select All"));
        QVERIFY(corner->toolTip().contains(QStringLiteral("Ctrl+A")));
        m_view->setCurrentCell({3, 3});
        corner->click();
        const QAbstractItemModel *model = m_view->model();
        QVERIFY(m_view->selectionModel()->isSelected(model->index(0, 0)));
        QVERIFY(m_view->selectionModel()->isSelected(model->index(model->rowCount() - 1, model->columnCount() - 1)));
        if (qEnvironmentVariableIsSet("CORNER_SCREENSHOT")) {
            const QString path = qEnvironmentVariable("CORNER_SCREENSHOT");
            const QRect area(QPoint(0, 0), QSize(corner->width() * 3, corner->height() * 3));
            QTest::mouseMove(m_view->viewport(), QPoint(200, 200));
            QTest::qWait(200);
            m_view->grab(area).save(path);
            QTest::mouseMove(corner, corner->rect().center());
            QTest::qWait(200);
            m_view->grab(area).save(QString(path).replace(QStringLiteral(".png"), QStringLiteral("-hover.png")));
            QTest::mouseMove(m_view->viewport(), QPoint(200, 200));
        }
        m_view->setCurrentCell({0, 0});
    }

    void rowHeaderFitsRowNumbers()
    {
        // As narrow as the row numbers on screen, growing as longer ones scroll into view (as in Microsoft Excel).
        QHeaderView *rows = m_view->verticalHeader();
        m_view->setCurrentCell({0, 0});
        QTRY_COMPARE(m_view->verticalScrollBar()->value(), 0);
        const int narrow = rows->width();
        QVERIFY(narrow < QFontMetrics(rows->font()).horizontalAdvance(QStringLiteral("1048576")));

        m_view->setCurrentCell({99999, 0});
        QTRY_VERIFY(rows->width() > narrow);
        QCOMPARE(m_view->viewport()->x(), rows->width() + m_view->frameWidth());

        // Frozen panes keep their row header lined up with the grid's.
        action("freeze_top_row")->trigger();
        const QList<FrozenView *> overlays = m_view->findChildren<FrozenView *>();
        QCOMPARE(overlays.size(), 1);
        QCOMPARE(overlays.first()->verticalHeader()->width(), rows->width());

        m_view->setCurrentCell({0, 0});
        m_view->scrollToTop();
        QTRY_COMPARE(rows->width(), narrow);
        QCOMPARE(overlays.first()->verticalHeader()->width(), narrow);
        action("freeze_panes")->trigger(); // unfreeze
        QTRY_COMPARE(m_view->findChildren<FrozenView *>().size(), 0);
    }

    void filterDropDown()
    {
        // Data ▸ Filter puts drop-down buttons on the header row of the data around the active cell.
        auto *window = new MainWindow;
        window->newDocument();
        window->resize(1000, 600);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        auto *view = window->findChild<SheetView *>();
        Workbook *wb = window->document()->workbook();
        Sheet *s = wb->sheet(0);
        const QStringList rows[] = {{QStringLiteral("Name"), QStringLiteral("Units")},
                                    {QStringLiteral("b"), QStringLiteral("2")},
                                    {QStringLiteral("a"), QStringLiteral("30")},
                                    {QStringLiteral("B"), QStringLiteral("4")}};
        for (int r = 0; r < 4; ++r) {
            for (int c = 0; c < 2; ++c) {
                wb->setCellInput(s, r, c, rows[r].at(c));
            }
        }
        QAction *filter = window->actionCollection()->action(QStringLiteral("filter"));
        QAction *clear = window->actionCollection()->action(QStringLiteral("filter_clear"));
        view->setCurrentCell({1, 0});
        filter->trigger();
        QCOMPARE(s->autoFilter().range, CellRange(0, 0, 3, 1));
        QVERIFY(filter->isChecked());
        QVERIFY(!clear->isEnabled());

        // The button sits at the header cell's bottom right; clicking it opens the drop-down
        // without moving the selection.
        const auto buttonPos = [](QAbstractItemView *v, int column) {
            return v->visualRect(v->model()->index(0, column)).bottomRight() - QPoint(4, 4);
        };
        QVERIFY(view->filterButtonAt(view, buttonPos(view, 0)).isValid());
        QVERIFY(!view->filterButtonAt(view, view->visualRect(view->model()->index(0, 0)).topLeft() + QPoint(3, 3)).isValid());
        QVERIFY(!view->filterButtonAt(view, buttonPos(view, 2)).isValid()); // outside the filter
        QTest::mouseClick(view->viewport(), Qt::LeftButton, {}, buttonPos(view, 0));
        QPointer<FilterPopup> popup = window->findChild<FilterPopup *>();
        QVERIFY(popup);
        QTRY_VERIFY(popup->isVisible());
        QCOMPARE(view->currentCell(), CellPosition(1, 0));
        // One entry per value, whatever its case.
        QCOMPARE(popup->listedValues(), (QStringList{QStringLiteral("a"), QStringLiteral("b")}));
        QVERIFY(!popup->chosenFilter()); // everything ticked: no filter
        popup->setCheckedValues({QStringLiteral("b")});
        QTest::keyClick(popup, Qt::Key_Return);
        QTRY_VERIFY(!popup);
        QVERIFY(s->autoFilter().columnFilter(0));
        QVERIFY(!view->isRowHidden(1));
        QVERIFY(view->isRowHidden(2));
        QVERIFY(!view->isRowHidden(3));
        QVERIFY(clear->isEnabled());

        // The other column now lists only the values of the rows still shown; Alt+Down opens it.
        view->setCurrentCell({0, 1});
        QTest::keyClick(view, Qt::Key_Down, Qt::AltModifier);
        popup = window->findChild<FilterPopup *>();
        QVERIFY(popup);
        QCOMPARE(popup->listedValues(), (QStringList{QStringLiteral("2"), QStringLiteral("4")}));
        QCOMPARE(view->currentCell(), CellPosition(0, 1));
        QTest::keyClick(popup, Qt::Key_Escape);
        QTRY_VERIFY(!popup);

        // With the header row frozen, its buttons work in the frozen pane too.
        window->actionCollection()->action(QStringLiteral("freeze_top_row"))->trigger();
        auto *frozen = view->findChild<FrozenView *>();
        QVERIFY(frozen);
        QTest::mouseClick(frozen->viewport(), Qt::LeftButton, {}, buttonPos(frozen, 1));
        popup = window->findChild<FilterPopup *>();
        QVERIFY(popup);
        popup->close();
        QTRY_VERIFY(!popup);

        clear->trigger();
        QVERIFY(!view->isRowHidden(2));
        QVERIFY(s->autoFilter().isValid());
        filter->trigger(); // off again
        QVERIFY(!s->autoFilter().isValid());
        QVERIFY(!filter->isChecked());
        QVERIFY(!view->filterButtonAt(view, buttonPos(view, 0)).isValid());

        wb->undoStack()->setClean();
        delete window;
    }

    void sortDialogLevels()
    {
        Workbook wb;
        wb.initializeEmpty();
        Sheet *s = wb.sheet(0);
        wb.setCellInput(s, 0, 0, QStringLiteral("Name"));
        wb.setCellInput(s, 0, 1, QStringLiteral("Units"));
        wb.setCellInput(s, 1, 0, QStringLiteral("a"));
        wb.setCellInput(s, 1, 1, QStringLiteral("3"));
        SortDialog dialog(&wb, s, CellRange(0, 0, 1, 1), true, 1);
        QCOMPARE(dialog.keys().size(), 1);
        QCOMPARE(dialog.keys().first().column, 1);
        QVERIFY(dialog.hasHeader());
        // Columns are named by their headers, orders by what the column holds.
        const QList<QComboBox *> combos = dialog.findChildren<QComboBox *>();
        QCOMPARE(combos.size(), 3);
        QCOMPARE(combos.at(0)->currentText(), QStringLiteral("Units"));
        QCOMPARE(combos.at(2)->currentText(), i18nc("@item:inlistbox sort order", "Smallest to Largest"));
        for (auto *button : dialog.findChildren<QPushButton *>()) {
            if (button->text() == i18nc("@action:button", "&Add Level")) {
                button->click();
            }
        }
        QCOMPARE(dialog.keys().size(), 2);
        QCOMPARE(dialog.keys().last().column, 0); // the column not sorted by yet
    }

    void cleanupTestCase()
    {
        m_window->document()->workbook()->undoStack()->setClean();
        m_window->close();
    }
};

QTEST_MAIN(MainWindowTest)
#include "mainwindowtest.moc"
