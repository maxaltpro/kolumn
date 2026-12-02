/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "mainwindow.h"

#include "accessibilitychecker.h"
#include "backstage.h"
#include "core/numberformat.h"
#include "core/workbook.h"
#include "dialogs/settingsdialog.h"
#include "document.h"
#include "formulabar.h"
#include "kolumn_debug.h"
#include "kolumnsettings.h"
#include "ribbon/ribbon.h"
#include "sheetmodel.h"
#include "sheetprinter.h"
#include "sheettabbar.h"
#include "sheetview.h"
#include "statusbar.h"
#include "titlestrip.h"
#include "trayicon.h"
#include "welcomeview.h"

#include <KActionCollection>
#include <KConfigGroup>
#include <KFontAction>
#include <KFontSizeAction>
#include <KGuiItem>
#include <KLocalizedString>
#include <KMessageBox>
#include <KMessageWidget>
#include <KNotification>
#include <KRecentFilesAction>
#include <KSharedConfig>
#include <KStandardGuiItem>
#include <KToggleAction>

#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDockWidget>
#include <QDragEnterEvent>
#include <QEventLoop>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QPrintDialog>
#include <QPrinter>
#include <QPushButton>
#include <QScrollBar>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStyle>
#include <QToolButton>
#include <QUndoStack>
#include <QVBoxLayout>

namespace
{
QList<MainWindow *> s_windows;

QString fileFilters(bool forSaving)
{
    QStringList filters;
    if (!forSaving) {
        filters << i18nc("@item file filter", "All Spreadsheets (*.xlsx *.xlsm *.ods)");
    }
    filters << i18nc("@item file filter", "Microsoft Excel Workbook (*.xlsx)");
    filters << i18nc("@item file filter", "OpenDocument Spreadsheet (*.ods)");
    return filters.join(QStringLiteral(";;"));
}
}

MainWindow::MainWindow(QWidget *parent)
    : KMainWindow(parent)
    , m_actions(new KActionCollection(this))
{
    s_windows.append(this);
    setAttribute(Qt::WA_DeleteOnClose);
    setAcceptDrops(true);
    setObjectName(QStringLiteral("MainWindow#"));

    // The workspace: ribbon, inline messages, formula bar, grid, status bar.
    m_central = new QStackedWidget(this);
    m_workspace = new QWidget(m_central);
    auto *layout = new QVBoxLayout(m_workspace);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    m_ribbon = new Ribbon(m_workspace);
    m_message = new KMessageWidget(m_workspace);
    m_message->setVisible(false);
    m_message->setWordWrap(true);
    m_message->setCloseButtonVisible(true);

    m_view = new SheetView(m_workspace);
    m_tabBar = new SheetTabBar;
    m_statusBar = new StatusBar(this);
    setStatusBar(m_statusBar);

    setupActions();

    m_formulaBar = new FormulaBar(action(QStringLiteral("insert_function")), m_workspace);
    m_formulaBar->setVisible(KolumnSettings::showFormulaBar());

    // The title strip: Quick Access Toolbar, Search and Settings, coloured like the title bar.
    m_titleStrip = new TitleStrip(this);
    for (const QString &name : {QStringLiteral("file_save"), QStringLiteral("edit_undo"), QStringLiteral("edit_redo")}) {
        m_titleStrip->addQuickAccessAction(action(name));
    }
    auto *search = new QLineEdit;
    search->setPlaceholderText(i18nc("@info:placeholder", "Search (Alt+Q)"));
    search->addAction(QIcon::fromTheme(QStringLiteral("search")), QLineEdit::LeadingPosition);
    search->setMaximumWidth(420);
    search->setMinimumWidth(240);
    search->setReadOnly(true);
    search->setAccessibleName(i18nc("@info:whatsthis accessible name", "Search commands"));
    search->installEventFilter(this);
    search->setObjectName(QStringLiteral("commandSearch"));
    m_titleStrip->setSearchWidget(search);

    // KDE's Settings menu, which a ribbon window has no menu bar for.
    auto *settingsButton = m_titleStrip->addTrailingButton();
    auto *settingsMenu = new QMenu(settingsButton);
    settingsMenu->addAction(action(QStringLiteral("colorscheme_menu")));
    settingsMenu->addSeparator();
    settingsMenu->addAction(action(QStringLiteral("options_configure_keybinding")));
    settingsMenu->addAction(action(QStringLiteral("options_configure")));
    settingsButton->setMenu(settingsMenu);
    settingsButton->setPopupMode(QToolButton::InstantPopup);
    settingsButton->setIcon(QIcon::fromTheme(QStringLiteral("configure")));
    settingsButton->setText(i18nc("@action:button settings menu", "Settings"));
    settingsButton->setToolTip(settingsButton->text());
    settingsButton->setAccessibleName(settingsButton->text());
    settingsButton->setObjectName(QStringLiteral("settingsMenuButton"));

    // A little window colour between the title strip and the ribbon, so the selected tab's
    // accent line doesn't run into the strip.
    layout->addSpacing(style()->pixelMetric(QStyle::PM_LayoutVerticalSpacing) / 2);
    layout->addWidget(m_ribbon);
    layout->addWidget(m_message);
    layout->addWidget(m_formulaBar);
    layout->addWidget(m_view, 1);

    // The sheet row under the grid, as in Microsoft Excel: tabs (at their full height) and "+" on the
    // left, the horizontal scroll bar taking the rest. The grid's own scroll bar stays the
    // single source of truth (frozen panes follow it); the visible one mirrors it.
    auto *sheetRow = new QWidget(m_workspace);
    auto *sheetRowLayout = new QHBoxLayout(sheetRow);
    sheetRowLayout->setContentsMargins(0, 0, 0, 0);
    sheetRowLayout->setSpacing(0);
    m_tabBar->setParent(sheetRow);
    m_tabBar->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    sheetRowLayout->addWidget(m_tabBar);
    auto *hScroll = new QScrollBar(Qt::Horizontal, sheetRow);
    hScroll->setObjectName(QStringLiteral("sheetScrollBar"));
    hScroll->setMinimumWidth(fontMetrics().averageCharWidth() * 24);
    sheetRowLayout->addWidget(hScroll, 1, Qt::AlignVCenter);
    layout->addWidget(sheetRow);
    QScrollBar *gridScroll = m_view->horizontalScrollBar();
    const auto syncScroll = [hScroll, gridScroll] {
        hScroll->setRange(gridScroll->minimum(), gridScroll->maximum());
        hScroll->setPageStep(gridScroll->pageStep());
        hScroll->setSingleStep(gridScroll->singleStep());
        hScroll->setValue(gridScroll->value());
    };
    connect(gridScroll, &QScrollBar::rangeChanged, hScroll, syncScroll);
    connect(gridScroll, &QScrollBar::valueChanged, hScroll, syncScroll);
    connect(hScroll, &QScrollBar::valueChanged, gridScroll, &QScrollBar::setValue);
    // Its arrows scroll on past the end of the range, like the grid's own (see SheetView).
    connect(hScroll, &QAbstractSlider::actionTriggered, m_view, [this, hScroll](int action) {
        m_view->extendScrollRange(hScroll, Qt::Horizontal, action);
    });
    m_view->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    syncScroll();
    m_view->viewport()->installEventFilter(this);
    m_view->installEventFilter(this);

    m_central->addWidget(m_workspace);
    Backstage::Actions backstageActions;
    backstageActions.open = action(QStringLiteral("file_open"));
    backstageActions.save = action(QStringLiteral("file_save"));
    backstageActions.saveAs = action(QStringLiteral("file_save_as"));
    backstageActions.close = action(QStringLiteral("file_close"));
    backstageActions.options = action(QStringLiteral("options_configure"));
    backstageActions.print = action(QStringLiteral("file_print"));
    m_backstage = new Backstage(backstageActions, m_central);
    m_central->addWidget(m_backstage);
    connect(m_backstage, &Backstage::slidOut, this, [this] {
        // Unless something else took over meanwhile (File ▸ Close shows the welcome page).
        if (m_central->currentWidget() == m_backstage) {
            showWorkspace();
        }
    });

    // Kate-style welcome page, shown at startup in front of a blank workbook.
    m_welcome = new WelcomeView(m_central);
    m_central->addWidget(m_welcome);
    connect(m_welcome, &WelcomeView::newWorkbookRequested, this, [this] {
        showBackstage(false);
    });
    connect(m_welcome, &WelcomeView::closeRequested, this, [this] {
        showBackstage(false);
    });
    connect(m_welcome, &WelcomeView::openWorkbookRequested, this, &MainWindow::fileOpen);
    connect(m_welcome, &WelcomeView::openUrlRequested, this, &MainWindow::openUrl);
    connect(m_welcome, &WelcomeView::handbookRequested, this, [this] {
        action(QStringLiteral("help_contents"))->trigger();
    });
    connect(m_welcome, &WelcomeView::removeRecentUrlRequested, this, [this](const QUrl &url) {
        m_recentFiles->removeUrl(url);
        m_recentFiles->saveEntries(KSharedConfig::openConfig()->group(QStringLiteral("Recent Files")));
        m_welcome->setRecentUrls(m_recentFiles->urls());
    });
    connect(m_welcome, &WelcomeView::clearRecentUrlsRequested, this, [this] {
        m_recentFiles->clear();
        m_recentFiles->saveEntries(KSharedConfig::openConfig()->group(QStringLiteral("Recent Files")));
        m_welcome->setRecentUrls({});
    });
    // The title strip stays on top of the workbook and the File view, like the title bar it extends
    // (the Quick Access Toolbar only applies to the workbook). The welcome page has no use for it.
    auto *frame = new QWidget(this);
    auto *frameLayout = new QVBoxLayout(frame);
    frameLayout->setContentsMargins(0, 0, 0, 0);
    frameLayout->setSpacing(0);
    frameLayout->addWidget(m_titleStrip);
    frameLayout->addWidget(m_central, 1);
    const auto updateTitleStrip = [this] {
        m_titleStrip->setVisible(m_central->currentWidget() != m_welcome);
        m_titleStrip->setQuickAccessVisible(m_central->currentWidget() == m_workspace);
    };
    connect(m_central, &QStackedWidget::currentChanged, this, updateTitleStrip);
    updateTitleStrip();
    setCentralWidget(frame);

    setupRibbon();
    m_ribbon->updateHeight();
    m_ribbon->setCollapsed(KolumnSettings::ribbonCollapsed());
    action(QStringLiteral("view_collapse_ribbon"))->setChecked(KolumnSettings::ribbonCollapsed());
    connect(m_ribbon, &Ribbon::collapsedChanged, this, [this](bool collapsed) {
        const QSignalBlocker blocker(action(QStringLiteral("view_collapse_ribbon")));
        action(QStringLiteral("view_collapse_ribbon"))->setChecked(collapsed);
        KolumnSettings::setRibbonCollapsed(collapsed);
        KolumnSettings::self()->save();
    });
    connect(m_ribbon, &Ribbon::fileButtonClicked, this, [this] {
        showBackstage(true);
        m_backstage->showPage(Backstage::Page::Info);
    });

    // Backstage
    connect(m_backstage, &Backstage::backRequested, this, [this] {
        showBackstage(false);
    });
    connect(m_backstage, &Backstage::newWorkbookRequested, this, [this] {
        showBackstage(false);
        if (m_document && m_document->isUntitled() && !m_document->isModified()) {
            return; // the current blank workbook is what the user wants
        }
        action(QStringLiteral("file_new"))->trigger();
    });
    connect(m_backstage, &Backstage::openUrlRequested, this, [this](const QUrl &url) {
        showBackstage(false);
        openUrl(url);
    });
    connect(m_backstage, &Backstage::exportPdfRequested, this, &MainWindow::exportPdf);
    connect(m_backstage, &Backstage::changeFileTypeRequested, this, [this](DocumentIO::Format format) {
        fileSaveAs(format);
    });

    // View
    connect(m_view, &SheetView::currentCellChanged, this, [this] {
        updateActionsForCell();
        updateFormulaBar();
    });
    connect(m_view, &SheetView::filterMenuRequested, this, [this](int, int column, const QRect &cell) {
        showFilterMenu(column, cell);
    });
    connect(m_view, &SheetView::selectionRangesChanged, this, [this] {
        updateStatusStatistics();
        const CellRange r = m_view->activeRange();
        if (!r.isSingleCell() && QApplication::mouseButtons() != Qt::NoButton) {
            // While dragging, the Name Box shows the size of the selection, like Microsoft Excel.
            m_formulaBar->setReference(i18nc("@info rows x columns", "%1R × %2C", r.rowCount(), r.columnCount()));
        } else {
            m_formulaBar->setReference(m_view->currentCell().toString());
        }
    });
    connect(m_view, &SheetView::modeChanged, this, [this](SheetView::Mode mode) {
        switch (mode) {
        case SheetView::Mode::Ready:
            m_statusBar->setModeText(i18nc("@info:status cell mode", "Ready"));
            updateFormulaBar();
            break;
        case SheetView::Mode::Enter:
            m_statusBar->setModeText(i18nc("@info:status cell mode", "Enter"));
            break;
        case SheetView::Mode::Edit:
            m_statusBar->setModeText(i18nc("@info:status cell mode", "Edit"));
            break;
        case SheetView::Mode::Point:
            m_statusBar->setModeText(i18nc("@info:status cell mode", "Point"));
            break;
        }
        m_formulaBar->setEditingButtonsEnabled(mode != SheetView::Mode::Ready);
    });
    connect(m_view, &SheetView::editorTextChanged, m_formulaBar, &FormulaBar::mirror);
    connect(m_view, &SheetView::zoomChanged, m_statusBar, &StatusBar::setZoom);
    connect(m_view, &SheetView::deleteRequested, this, [this] {
        clearSelection(1);
    });
    connect(m_view, &SheetView::fillSelectionRequested, this, &MainWindow::fillSelectionWith);
    connect(m_view, &SheetView::autoFillRequested, this, &MainWindow::autoFill);
    connect(m_view, &SheetView::sheetSwitchRequested, this, [this](int delta) {
        int index = m_document->workbook()->indexOf(m_sheet);
        do {
            index += delta;
        } while (index >= 0 && index < m_document->workbook()->sheetCount() && m_document->workbook()->sheet(index)->isHidden());
        if (Sheet *s = m_document->workbook()->sheet(index)) {
            setCurrentSheet(s);
        }
    });
    connect(m_view, &SheetView::columnWidthsChanged, this, [this](const QList<int> &columns, double width) {
        m_document->workbook()->setColumnWidths(m_sheet, columns, width);
    });
    connect(m_view, &SheetView::rowHeightsChanged, this, [this](const QList<int> &rows, double height) {
        m_document->workbook()->setRowHeights(m_sheet, rows, height);
    });
    connect(m_view, &SheetView::autoFitColumnsRequested, this, &MainWindow::autoFitColumns);
    connect(m_view, &QWidget::customContextMenuRequested, this, &MainWindow::cellContextMenu);
    connect(m_view, &SheetView::headerContextMenuRequested, this, &MainWindow::headerContextMenu);

    // Formula bar
    connect(m_formulaBar, &FormulaBar::committed, this, &MainWindow::commitFormulaBar);
    connect(m_formulaBar, &FormulaBar::cancelled, this, [this] {
        m_view->cancelEditing();
        m_view->setFocus();
    });
    connect(m_formulaBar, &FormulaBar::goToRequested, this, &MainWindow::goTo);
    connect(m_formulaBar, &FormulaBar::editingStarted, this, [this] {
        m_statusBar->setModeText(i18nc("@info:status cell mode", "Edit"));
    });

    // Sheet tabs
    connect(m_tabBar, &SheetTabBar::sheetActivated, this, &MainWindow::setCurrentSheet);
    connect(m_tabBar, &SheetTabBar::addSheetRequested, this, [this] {
        // The (+) button adds a sheet after the current one.
        Sheet *s = m_document->workbook()->insertSheet(m_document->workbook()->indexOf(m_sheet) + 1);
        setCurrentSheet(s);
    });
    connect(m_tabBar, &SheetTabBar::renameRequested, this, &MainWindow::renameSheet);
    connect(m_tabBar, &SheetTabBar::contextMenuRequested, this, &MainWindow::sheetContextMenu);
    connect(m_tabBar, &SheetTabBar::sheetMoved, this, [this](Sheet *s, int index) {
        m_document->workbook()->moveSheet(s, index);
    });

    // Status bar
    connect(m_statusBar, &StatusBar::zoomRequested, m_view, &SheetView::setZoom);
    connect(m_statusBar, &StatusBar::zoomDialogRequested, this, &MainWindow::zoomDialog);
    connect(m_statusBar, &StatusBar::accessibilityPaneRequested, this, [this] {
        checkAccessibility(true);
    });

    // AutoRecover
    connect(&m_autoRecoverTimer, &QTimer::timeout, this, &MainWindow::writeAutoRecover);
    m_autoRecoverTimer.setInterval(KolumnSettings::autoRecoverInterval() * 60 * 1000);
    if (KolumnSettings::autoRecoverEnabled()) {
        m_autoRecoverTimer.start();
    }
    m_accessibilityTimer.setSingleShot(true);
    m_accessibilityTimer.setInterval(1500);
    connect(&m_accessibilityTimer, &QTimer::timeout, this, [this] {
        checkAccessibility(false);
    });

    // Tray icon (application-wide)
    TrayIcon::instance()->updateFromSettings();
    connect(TrayIcon::instance(), &TrayIcon::newWorkbookRequested, this, [this] {
        if (s_windows.last() == this) {
            action(QStringLiteral("file_new"))->trigger();
        }
    });
    connect(TrayIcon::instance(), &TrayIcon::openRequested, this, [this] {
        if (s_windows.last() == this) {
            raise();
            activateWindow();
            fileOpen();
        }
    });

    setAutoSaveSettings(QStringLiteral("MainWindow"), true);
    resize(1280, 800);
}

void MainWindow::silenceDocument(Document *document)
{
    // A document on its way out: disconnect everyone from it, its workbook and undo stack.
    document->workbook()->undoStack()->disconnect();
    document->workbook()->disconnect();
    document->disconnect();
}

MainWindow::~MainWindow()
{
    // The document is destroyed with the window's children; its undo stack then clears
    // itself and emits signals. Nothing may react any more: this window is half gone.
    if (m_document) {
        silenceDocument(m_document);
    }
    s_windows.removeAll(this);
    m_recentFiles->saveEntries(KSharedConfig::openConfig()->group(QStringLiteral("Recent Files")));
}

QList<MainWindow *> MainWindow::windows()
{
    return s_windows;
}

void MainWindow::newDocument()
{
    auto *document = new Document(this);
    document->createNew();
    bindDocument(document);
}

void MainWindow::bindDocument(Document *document)
{
    Document *old = m_document;
    m_document = document;
    m_cutSheet = nullptr;
    m_cutRange = CellRange();
    Workbook *workbook = document->workbook();

    delete m_model;
    m_model = new SheetModel(workbook, this);
    applyDefaultFont();
    m_view->setSheetModel(m_model);
    m_tabBar->setWorkbook(workbook);

    QUndoStack *undo = workbook->undoStack();
    QAction *undoAction = action(QStringLiteral("edit_undo"));
    QAction *redoAction = action(QStringLiteral("edit_redo"));
    undoAction->setEnabled(undo->canUndo());
    redoAction->setEnabled(undo->canRedo());
    connect(undo, &QUndoStack::canUndoChanged, undoAction, &QAction::setEnabled);
    connect(undo, &QUndoStack::canRedoChanged, redoAction, &QAction::setEnabled);
    connect(undo, &QUndoStack::undoTextChanged, undoAction, [undoAction](const QString &text) {
        undoAction->setToolTip(text.isEmpty() ? i18nc("@info:tooltip", "Undo") : i18nc("@info:tooltip", "Undo %1", text));
    });
    connect(undo, &QUndoStack::redoTextChanged, redoAction, [redoAction](const QString &text) {
        redoAction->setToolTip(text.isEmpty() ? i18nc("@info:tooltip", "Redo") : i18nc("@info:tooltip", "Redo %1", text));
    });
    connect(undo, &QUndoStack::indexChanged, this, [this] {
        // Any edit ends the copy marquee, as in Microsoft Excel.
        if (!m_cutSheet) {
            m_view->setCopyRange(CellRange());
        }
        updateStatusStatistics();
        scheduleAccessibilityCheck();
    });

    connect(document, &Document::modifiedChanged, this, &MainWindow::updateCaption);
    connect(document, &Document::urlChanged, this, &MainWindow::updateCaption);
    connect(document, &Document::fileChangedOnDisk, this, [this] {
        auto *reload = new QAction(QIcon::fromTheme(QStringLiteral("view-refresh")), i18nc("@action:button", "Reload"), this);
        connect(reload, &QAction::triggered, this, [this] {
            m_message->animatedHide();
            const QUrl url = m_document->url();
            auto *fresh = new Document(this);
            connect(fresh, &Document::loadFinished, this, [this, fresh](bool ok, const QString &error) {
                if (ok) {
                    bindDocument(fresh); // releases the old document
                } else {
                    showMessage(error, KMessageWidget::Error);
                    fresh->deleteLater();
                }
            });
            fresh->load(url);
        });
        showMessage(i18n("This workbook was changed by another program."), KMessageWidget::Warning, {reload});
        if (!isActiveWindow() && KolumnSettings::notifyWhenInBackground()) {
            auto *n = new KNotification(QStringLiteral("fileChangedOnDisk"));
            n->setTitle(m_document->displayName());
            n->setText(i18n("The workbook was changed by another program."));
            n->sendEvent();
        }
    });

    connect(workbook, &Workbook::sheetsChanged, this, [this] {
        m_tabBar->rebuild();
        if (m_document->workbook()->indexOf(m_sheet) < 0 || m_sheet->isHidden()) {
            for (int i = 0; i < m_document->workbook()->sheetCount(); ++i) {
                if (!m_document->workbook()->sheet(i)->isHidden()) {
                    setCurrentSheet(m_document->workbook()->sheet(i));
                    break;
                }
            }
        } else {
            m_tabBar->setCurrentSheet(m_sheet);
        }
    });
    connect(workbook, &Workbook::sheetLayoutChanged, this, [this](Sheet *s) {
        if (s == m_sheet) {
            m_view->applyLayout();
            updateActionsForCell();
        }
    });
    connect(workbook, &Workbook::recalculated, this, [this] {
        const auto circular = m_document->workbook()->circularReferences();
        m_statusBar->setCircularReference(circular.isEmpty() ? QString() : circular.first().second.toString());
        updateFormulaBar();
    });

    document->setWatchForChanges(KolumnSettings::watchFilesForChanges());

    // Show the first visible sheet.
    Sheet *first = nullptr;
    for (int i = 0; i < workbook->sheetCount() && !first; ++i) {
        if (!workbook->sheet(i)->isHidden()) {
            first = workbook->sheet(i);
        }
    }
    m_sheet = nullptr;
    setCurrentSheet(first ? first : workbook->sheet(0));
    m_backstage->setDocument(document, m_sheet);
    updateCaption();
    scheduleAccessibilityCheck();

    if (old && old != document) {
        // Its undo stack clears on deletion; it must not disable Undo for the new document.
        silenceDocument(old);
        old->deleteLater();
    }
}

void MainWindow::setCurrentSheet(Sheet *sheet)
{
    if (!sheet || sheet == m_sheet) {
        return;
    }
    m_view->commitEditing();
    m_sheet = sheet;
    m_model->setSheet(sheet);
    m_view->setZoom(sheet->zoom());
    m_statusBar->setZoom(sheet->zoom());
    m_view->applyLayout();
    m_view->setCurrentCell(sheet->activeCell());
    // Scroll again once the window has its final size (on load it isn't laid out yet).
    QMetaObject::invokeMethod(
        m_view,
        [view = m_view] {
            view->scrollTo(view->currentIndex());
        },
        Qt::QueuedConnection);
    m_tabBar->setCurrentSheet(sheet);
    m_backstage->setDocument(m_document, sheet);
    updateActionsForCell();
    updateFormulaBar();
    updateStatusStatistics();
}

void MainWindow::applyDefaultFont()
{
    QFont font = QApplication::font();
    if (!KolumnSettings::useSystemFont() && m_document) {
        const Workbook *wb = m_document->workbook();
        if (!wb->defaultFontFamily().isEmpty()) {
            font.setFamily(wb->defaultFontFamily());
        }
        if (wb->defaultFontSize() > 0) {
            font.setPointSizeF(wb->defaultFontSize());
        }
    }
    if (m_model) {
        m_model->setDefaultFont(font);
    }
}

void MainWindow::updateCaption()
{
    if (!m_document) {
        return;
    }
    setCaption(m_document->displayName(), m_document->isModified());
    m_recentFiles->saveEntries(KSharedConfig::openConfig()->group(QStringLiteral("Recent Files")));
}

void MainWindow::updateFormulaBar()
{
    if (!m_model || m_view->activeEditor() || m_formulaBar->isEditing()) {
        return;
    }
    const CellPosition pos = m_view->currentCell();
    const CellRange merge = m_sheet ? m_sheet->mergeAt(pos.row, pos.column) : CellRange();
    const CellPosition anchor = merge.isValid() ? merge.topLeft() : pos;
    m_formulaBar->setReference(pos.toString());
    const CellFormat &f = m_document->workbook()->cellFormat(m_sheet, anchor.row, anchor.column);
    const Cell *cell = m_sheet->cell(anchor);
    // "Hidden" formulas are only concealed on protected sheets; show them otherwise.
    Q_UNUSED(f)
    m_formulaBar->setContent(cell ? m_model->editText(anchor.row, anchor.column) : QString());
}

void MainWindow::updateActionsForCell()
{
    if (!m_sheet) {
        return;
    }
    m_updatingUi = true;
    const CellFormat &f = activeFormat();
    auto setChecked = [this](const QString &name, bool on) {
        if (QAction *a = action(name)) {
            const QSignalBlocker blocker(a);
            a->setChecked(on);
        }
    };
    setChecked(QStringLiteral("format_bold"), f.bold);
    setChecked(QStringLiteral("format_italic"), f.italic);
    setChecked(QStringLiteral("format_underline"), f.underline != CellFormat::Underline::None);
    setChecked(QStringLiteral("format_strikethrough"), f.strikeOut);
    setChecked(QStringLiteral("format_wrap"), f.wrapText);
    using H = CellFormat::HorizontalAlignment;
    using V = CellFormat::VerticalAlignment;
    setChecked(QStringLiteral("format_align_left"), f.horizontalAlignment == H::Left);
    setChecked(QStringLiteral("format_align_center"), f.horizontalAlignment == H::Center);
    setChecked(QStringLiteral("format_align_right"), f.horizontalAlignment == H::Right);
    setChecked(QStringLiteral("format_align_top"), f.verticalAlignment == V::Top);
    setChecked(QStringLiteral("format_align_middle"), f.verticalAlignment == V::Center);
    setChecked(QStringLiteral("format_align_bottom"), f.verticalAlignment == V::Bottom);
    const CellPosition pos = m_view->currentCell();
    setChecked(QStringLiteral("format_merge_center"), m_sheet->mergeAt(pos.row, pos.column).isValid());
    if (QAction *freeze = action(QStringLiteral("freeze_panes"))) {
        // Microsoft Excel turns "Freeze Panes" into "Unfreeze Panes" while panes are frozen.
        const bool frozen = m_sheet->frozenRows() > 0 || m_sheet->frozenColumns() > 0;
        freeze->setText(frozen ? i18nc("@action", "Unfreeze Panes") : i18nc("@action", "Freeze Panes"));
    }
    const bool filtered = m_sheet->autoFilter().isFiltered();
    action(QStringLiteral("filter_clear"))->setEnabled(filtered);
    action(QStringLiteral("filter_reapply"))->setEnabled(filtered);
    for (auto it = m_sheetToggles.cbegin(); it != m_sheetToggles.cend(); ++it) {
        const QSignalBlocker blocker(it.key());
        it.key()->setChecked(it.value()(m_sheet));
    }

    m_fontAction->setFont(f.fontFamily.isEmpty() ? m_model->defaultFont().family() : f.fontFamily);
    m_fontSizeAction->setFontSize(int(std::lround(f.fontSize > 0 ? f.fontSize : m_model->defaultFont().pointSizeF())));

    if (m_numberFormatBox) {
        int index = 0;
        switch (NumberFormat::category(f.numberFormat)) {
        case NumberFormat::Category::General:
            index = 0;
            break;
        case NumberFormat::Category::Number:
            index = 1;
            break;
        case NumberFormat::Category::Currency:
            index = 2;
            break;
        case NumberFormat::Category::Accounting:
            index = 3;
            break;
        case NumberFormat::Category::Date:
            index = f.numberFormat.contains(QLatin1String("mmmm")) || f.numberFormat.contains(QLatin1String("dddd")) ? 5 : 4;
            break;
        case NumberFormat::Category::Time:
            index = 6;
            break;
        case NumberFormat::Category::Percentage:
            index = 7;
            break;
        case NumberFormat::Category::Fraction:
            index = 8;
            break;
        case NumberFormat::Category::Scientific:
            index = 9;
            break;
        case NumberFormat::Category::Text:
            index = 10;
            break;
        case NumberFormat::Category::Custom:
            index = 1;
            break;
        }
        const QSignalBlocker blocker(m_numberFormatBox);
        m_numberFormatBox->setCurrentIndex(index);
    }
    m_updatingUi = false;
}

void MainWindow::updateStatusStatistics()
{
    if (m_document && m_sheet) {
        m_statusBar->updateStatistics(m_document->workbook(), m_sheet, m_view->selectedRanges());
    }
}

void MainWindow::scheduleAccessibilityCheck()
{
    m_accessibilityTimer.start();
}

void MainWindow::showMessage(const QString &text, int type, const QList<QAction *> &actions)
{
    for (QAction *a : m_message->actions()) {
        m_message->removeAction(a);
    }
    m_message->setText(text);
    m_message->setMessageType(KMessageWidget::MessageType(type));
    for (QAction *a : actions) {
        m_message->addAction(a);
    }
    m_message->animatedShow();
}

// ---- Files ----

void MainWindow::openUrl(const QUrl &url)
{
    if (!url.isValid()) {
        return;
    }
    // Already open? Switch to that window, as Microsoft Excel does.
    for (MainWindow *w : std::as_const(s_windows)) {
        if (w->m_document && w->m_document->url() == url) {
            w->showBackstage(false);
            w->raise();
            w->activateWindow();
            return;
        }
    }
    MainWindow *target = this;
    if (m_document && (!m_document->isUntitled() || m_document->isModified())) {
        target = new MainWindow;
        target->newDocument();
        target->show();
    }
    target->showBackstage(false);
    auto *document = new Document(target);
    target->m_statusBar->showMessage(i18nc("@info:status", "Opening %1…", url.fileName()));
    connect(document, &Document::loadFinished, target, [target, document, url](bool ok, const QString &error, const QStringList &warnings) {
        target->m_statusBar->clearMessage();
        if (!ok) {
            document->deleteLater();
            KMessageBox::error(target, error, i18nc("@title:window", "Cannot Open Workbook"));
            target->m_recentFiles->removeUrl(url);
            return;
        }
        target->bindDocument(document);
        target->m_recentFiles->addUrl(url);
        target->m_recentFiles->saveEntries(KSharedConfig::openConfig()->group(QStringLiteral("Recent Files")));
        if (!warnings.isEmpty()) {
            target->showMessage(warnings.join(u' '), KMessageWidget::Information);
        }
    });
    document->load(url);
}

void MainWindow::fileOpen()
{
    // QFileDialog uses the KDE file dialog (KIO) through the platform theme or portal.
    const QList<QUrl> urls = QFileDialog::getOpenFileUrls(this,
                                                          i18nc("@title:window", "Open"),
                                                          m_document && !m_document->isUntitled() ? m_document->url().adjusted(QUrl::RemoveFilename) : QUrl(),
                                                          fileFilters(false));
    for (const QUrl &url : urls) {
        openUrl(url);
    }
}

bool MainWindow::fileSave()
{
    m_view->commitEditing();
    if (m_document->isUntitled()) {
        return fileSaveAs();
    }
    connect(
        m_document,
        &Document::saveFinished,
        this,
        [this](bool ok, const QString &error) {
            if (ok) {
                removeAutoRecover();
                m_statusBar->showMessage(i18nc("@info:status", "Saved"), 3000);
                if (!isActiveWindow() && KolumnSettings::notifyWhenInBackground()) {
                    auto *n = new KNotification(QStringLiteral("saveCompleted"));
                    n->setTitle(m_document->displayName());
                    n->setText(i18n("The workbook was saved."));
                    n->sendEvent();
                }
                return;
            }
            if (!isActiveWindow()) {
                auto *n = new KNotification(QStringLiteral("saveFailed"));
                n->setTitle(m_document->displayName());
                n->setText(error);
                n->sendEvent();
            }
            KMessageBox::error(this, error, i18nc("@title:window", "Cannot Save Workbook"));
        },
        Qt::SingleShotConnection);
    m_document->save(m_document->url(), m_document->format());
    // Local saves finish synchronously; wait for remote (KIO) saves so callers such as queryClose() get a result.
    if (m_document->isBusy()) {
        QEventLoop loop;
        connect(m_document, &Document::saveFinished, &loop, &QEventLoop::quit);
        loop.exec();
    }
    return !m_document->isModified();
}

bool MainWindow::fileSaveAs(DocumentIO::Format preferred)
{
    m_view->commitEditing();
    DocumentIO::Format format = preferred != DocumentIO::Format::Unknown ? preferred : m_document->format();
    QString filter = format == DocumentIO::Format::Ods ? i18nc("@item file filter", "OpenDocument Spreadsheet (*.ods)")
                                                       : i18nc("@item file filter", "Microsoft Excel Workbook (*.xlsx)");
    QUrl start = m_document->isUntitled()
        ? QUrl::fromLocalFile(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + u'/' + m_document->displayName())
        : m_document->url();
    start = start.adjusted(QUrl::RemoveFilename).resolved(QUrl(QFileInfo(start.path()).completeBaseName() + u'.' + DocumentIO::fileExtension(format)));

    QFileDialog dialog(this, i18nc("@title:window", "Save As"));
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setNameFilters(fileFilters(true).split(QStringLiteral(";;")));
    dialog.selectNameFilter(filter);
    dialog.setDefaultSuffix(DocumentIO::fileExtension(format));
    dialog.selectUrl(start);
    connect(&dialog, &QFileDialog::filterSelected, &dialog, [&dialog](const QString &f) {
        dialog.setDefaultSuffix(f.contains(QLatin1String("ods")) ? QStringLiteral("ods") : QStringLiteral("xlsx"));
    });
    if (dialog.exec() != QDialog::Accepted || dialog.selectedUrls().isEmpty()) {
        return false;
    }
    const QUrl url = dialog.selectedUrls().first();
    format = DocumentIO::formatForFileName(url.fileName());
    if (format == DocumentIO::Format::Unknown) {
        format = dialog.selectedNameFilter().contains(QLatin1String("ods")) ? DocumentIO::Format::Ods : DocumentIO::Format::Xlsx;
    }
    bool ok = false;
    QEventLoop loop;
    connect(m_document, &Document::saveFinished, &loop, [&](bool success, const QString &error) {
        ok = success;
        if (!success) {
            KMessageBox::error(this, error, i18nc("@title:window", "Cannot Save Workbook"));
        }
        loop.quit();
    });
    m_document->save(url, format);
    if (m_document->isBusy()) {
        loop.exec();
    }
    if (ok) {
        removeAutoRecover();
        m_recentFiles->addUrl(url);
        updateCaption();
    }
    return ok;
}

void MainWindow::fileClose()
{
    // With other windows open, closing the workbook closes its window (as in Microsoft Excel).
    if (s_windows.size() > 1) {
        close();
        return;
    }
    // The last one: close the workbook but keep Kolumn running on the welcome page, as Kate does.
    if (!confirmCloseDocument()) {
        return;
    }
    newDocument(); // releases the old document
    showStartScreen();
}

bool MainWindow::queryClose()
{
    return confirmCloseDocument();
}

bool MainWindow::confirmCloseDocument()
{
    m_view->commitEditing();
    if (!m_document || !m_document->isModified()) {
        removeAutoRecover();
        return true;
    }
    // Microsoft Excel's question, with Save pre-selected as in Excel, and the destructive choice
    // marked with the red trash can Dolphin uses for deleting permanently.
    auto *dialog = new QDialog(this);
    dialog->setWindowTitle(i18nc("@title:window", "Save Changes"));
    auto *buttons = new QDialogButtonBox(dialog);
    QPushButton *save = buttons->addButton(QDialogButtonBox::Save);
    KGuiItem::assign(save, KStandardGuiItem::save());
    KGuiItem dontSave = KStandardGuiItem::dontSave();
    dontSave.setIcon(QIcon::fromTheme(QStringLiteral("edit-delete")));
    KGuiItem::assign(buttons->addButton(QDialogButtonBox::Discard), dontSave);
    KGuiItem::assign(buttons->addButton(QDialogButtonBox::Cancel), KStandardGuiItem::cancel());
    save->setDefault(true);
    save->setFocus();
    const auto answer = KMessageBox::createKMessageBox(dialog,
                                                       buttons,
                                                       QMessageBox::Warning,
                                                       i18n("Do you want to save your changes to \"%1\"?", m_document->displayName()),
                                                       {},
                                                       QString(),
                                                       nullptr,
                                                       KMessageBox::Notify);
    if (answer == QDialogButtonBox::Save) {
        return fileSave() && !m_document->isModified();
    }
    if (answer == QDialogButtonBox::Discard) {
        removeAutoRecover();
        return true;
    }
    return false;
}

void MainWindow::filePrint()
{
    m_view->commitEditing();
    QPrinter printer(QPrinter::HighResolution);
    SheetPrinter sheetPrinter(m_document->workbook(), m_sheet, m_model->defaultFont());
    sheetPrinter.configure(&printer);
    printer.setDocName(m_document->displayName());
    QPrintDialog dialog(&printer, this);
    dialog.setWindowTitle(i18nc("@title:window", "Print"));
    if (dialog.exec() == QDialog::Accepted) {
        sheetPrinter.print(&printer);
    }
}

void MainWindow::exportPdf()
{
    m_view->commitEditing();
    const QString base = m_document->isUntitled() ? m_document->displayName() : QFileInfo(m_document->url().path()).completeBaseName();
    const QString path =
        QFileDialog::getSaveFileName(this,
                                     i18nc("@title:window", "Export as PDF"),
                                     QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + u'/' + base + QStringLiteral(".pdf"),
                                     i18nc("@item file filter", "PDF Documents (*.pdf)"));
    if (path.isEmpty()) {
        return;
    }
    QPrinter printer(QPrinter::HighResolution);
    printer.setOutputFormat(QPrinter::PdfFormat);
    printer.setOutputFileName(path);
    printer.setDocName(m_document->displayName());
    printer.setCreator(QStringLiteral("Kolumn"));
    SheetPrinter sheetPrinter(m_document->workbook(), m_sheet, m_model->defaultFont());
    sheetPrinter.configure(&printer);
    sheetPrinter.print(&printer);
    m_statusBar->showMessage(i18nc("@info:status", "Exported to %1", path), 5000);
}

void MainWindow::showBackstage(bool show)
{
    if (show) {
        m_view->commitEditing();
        m_recentFiles->loadEntries(KSharedConfig::openConfig()->group(QStringLiteral("Recent Files")));
        m_backstage->setRecentUrls(m_recentFiles->urls());
        m_backstage->setDocument(m_document, m_sheet);
        if (m_central->currentWidget() == m_backstage) {
            m_backstage->slideIn(); // still visible while sliding out: turn around
        }
        m_central->setCurrentWidget(m_backstage);
        statusBar()->hide();
    } else if (m_central->currentWidget() == m_backstage && m_backstage->isVisible()) {
        m_backstage->slideOut(); // continues in showWorkspace()
    } else {
        showWorkspace();
    }
}

void MainWindow::showWorkspace()
{
    m_central->setCurrentWidget(m_workspace);
    statusBar()->show();
    m_view->setFocus();
}

void MainWindow::showStartScreen()
{
    m_recentFiles->loadEntries(KSharedConfig::openConfig()->group(QStringLiteral("Recent Files")));
    m_welcome->setRecentUrls(m_recentFiles->urls());
    m_central->setCurrentWidget(m_welcome);
    statusBar()->hide();
}

void MainWindow::showSettings()
{
    if (KConfigDialog::showDialog(QString::fromLatin1(SettingsDialog::Name))) {
        return;
    }
    auto *dialog = new SettingsDialog(this);
    connect(dialog, &KConfigDialog::settingsChanged, this, [] {
        for (MainWindow *w : std::as_const(s_windows)) {
            w->applyDefaultFont();
            w->m_view->applyLayout();
            w->m_autoRecoverTimer.setInterval(KolumnSettings::autoRecoverInterval() * 60 * 1000);
            if (KolumnSettings::autoRecoverEnabled()) {
                w->m_autoRecoverTimer.start();
            } else {
                w->m_autoRecoverTimer.stop();
            }
            if (w->m_document) {
                w->m_document->setWatchForChanges(KolumnSettings::watchFilesForChanges());
            }
            w->updateStatusStatistics();
        }
        TrayIcon::instance()->updateFromSettings();
    });
    dialog->show();
}

// ---- AutoRecover ----

QString MainWindow::autoRecoverPath() const
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/autorecover");
    QDir().mkpath(dir);
    return dir + u'/' + m_document->recoveryKey() + u'.' + DocumentIO::fileExtension(m_document->format());
}

void MainWindow::writeAutoRecover()
{
    if (!m_document || !m_document->isModified()) {
        return;
    }
    QString error;
    const QString path = autoRecoverPath();
    if (!m_document->saveCopy(path, m_document->format(), &error)) {
        qCWarning(KOLUMN_LOG) << "AutoRecover failed:" << error;
        if (KolumnSettings::notifyWhenInBackground()) {
            auto *n = new KNotification(QStringLiteral("autoRecoverFailed"));
            n->setTitle(m_document->displayName());
            n->setText(i18n("AutoRecover information could not be saved: %1", error));
            n->sendEvent();
        }
        TrayIcon::instance()->setNeedsAttention(i18n("AutoRecover failed"));
        return;
    }
    // Remember where the original lives so the recovery offer can name it.
    KConfigGroup group =
        KSharedConfig::openConfig(QStringLiteral("kolumnstaterc"), KConfig::NoGlobals, QStandardPaths::AppDataLocation)->group(QStringLiteral("AutoRecover"));
    group.writeEntry(QFileInfo(path).fileName(), m_document->isUntitled() ? m_document->displayName() : m_document->url().toString());
    group.sync();
}

void MainWindow::removeAutoRecover()
{
    if (!m_document) {
        return;
    }
    const QString path = autoRecoverPath();
    QFile::remove(path);
    KConfigGroup group =
        KSharedConfig::openConfig(QStringLiteral("kolumnstaterc"), KConfig::NoGlobals, QStandardPaths::AppDataLocation)->group(QStringLiteral("AutoRecover"));
    group.deleteEntry(QFileInfo(path).fileName());
    group.sync();
}

void MainWindow::offerRecovery()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/autorecover");
    const QStringList files = QDir(dir).entryList({QStringLiteral("*.xlsx"), QStringLiteral("*.ods")}, QDir::Files);
    if (files.isEmpty()) {
        return;
    }
    auto *open = new QAction(QIcon::fromTheme(QStringLiteral("document-open-recent")), i18nc("@action:button", "Open Recovered Workbooks"), this);
    auto *discard = new QAction(QIcon::fromTheme(QStringLiteral("edit-delete")), i18nc("@action:button", "Discard"), this);
    connect(open, &QAction::triggered, this, [this, dir, files] {
        m_message->animatedHide();
        for (const QString &f : files) {
            // Move out of the AutoRecover folder so the next crash check doesn't pick it up again.
            const QString target = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/recovered-") + f;
            QFile::remove(target);
            QFile::rename(dir + u'/' + f, target);
            openUrl(QUrl::fromLocalFile(target));
        }
    });
    connect(discard, &QAction::triggered, this, [this, dir, files] {
        m_message->animatedHide();
        for (const QString &f : files) {
            QFile::remove(dir + u'/' + f);
        }
    });
    showMessage(i18np("Kolumn recovered %1 workbook that was not saved before the program closed.",
                      "Kolumn recovered %1 workbooks that were not saved before the program closed.",
                      int(files.size())),
                KMessageWidget::Information,
                {open, discard});
}

// ---- Session management, drag and drop, events ----

void MainWindow::saveProperties(KConfigGroup &group)
{
    if (!m_document) {
        return;
    }
    if (m_document->isModified()) {
        writeAutoRecover();
    }
    group.writeEntry("Url", m_document->url());
}

void MainWindow::readProperties(const KConfigGroup &group)
{
    const QUrl url = group.readEntry("Url", QUrl());
    if (url.isValid() && !url.isEmpty()) {
        openUrl(url);
    } else {
        newDocument();
    }
}

void MainWindow::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls()) {
        event->acceptProposedAction();
    }
}

void MainWindow::dropEvent(QDropEvent *event)
{
    for (const QUrl &url : event->mimeData()->urls()) {
        openUrl(url);
    }
}

bool MainWindow::event(QEvent *event)
{
    switch (event->type()) {
    case QEvent::ApplicationFontChange:
        // The desktop font changed in System Settings: follow it.
        applyDefaultFont();
        m_view->applyLayout();
        break;
    case QEvent::WindowActivate:
        TrayIcon::instance()->clearAttention();
        s_windows.removeAll(this);
        s_windows.append(this); // most recently active last
        break;
    default:
        break;
    }
    return KMainWindow::event(event);
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (watched->objectName() == u"commandSearch" && (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::FocusIn)) {
        if (event->type() == QEvent::MouseButtonPress) {
            openCommandBar();
            return true;
        }
    }
    if (watched == m_view && event->type() == QEvent::Resize) {
        // Sheet tabs get up to 60 % of the row; the horizontal scroll bar keeps the rest.
        m_tabBar->setMaximumWidth(int(m_view->width() * 0.6));
    }
    if (watched->objectName() == u"formatPainterButton" && event->type() == QEvent::MouseButtonDblClick) {
        action(QStringLiteral("format_painter"))->setChecked(true);
        formatPainter(true);
        return true;
    }
    if (watched == m_view->viewport() && event->type() == QEvent::MouseButtonRelease && m_painterFormat) {
        // Apply the Format Painter once the new selection is made.
        const CellFormat format = *m_painterFormat;
        QMetaObject::invokeMethod(
            this,
            [this, format] {
                applyFormat(
                    [format](CellFormat &f) {
                        f = format;
                    },
                    i18nc("@action undo text", "Format Painter"));
                if (!m_painterSticky) {
                    m_painterFormat.reset();
                    action(QStringLiteral("format_painter"))->setChecked(false);
                    m_view->viewport()->unsetCursor();
                }
            },
            Qt::QueuedConnection);
    }
    return KMainWindow::eventFilter(watched, event);
}
