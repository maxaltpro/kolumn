/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include "core/cellformat.h"
#include "core/cellreference.h"
#include "gui/clipboard.h"
#include "io/documentio.h"

#include <KMainWindow>

#include <QPointer>
#include <QTimer>
#include <QUrl>

#include <functional>
#include <optional>

class AccessibilityPane;
class Backstage;
class WelcomeView;
class ColorButton;
class Document;
class FindReplaceDialog;
class FormulaBar;
class KActionCollection;
class KFontAction;
class KFontSizeAction;
class KMessageWidget;
class KRecentFilesAction;
class KToggleAction;
class QActionGroup;
class QComboBox;
class QDockWidget;
class QStackedWidget;
class QToolButton;
class Ribbon;
class TitleStrip;
struct PageSetup;
class Sheet;
class SheetModel;
class SheetTabBar;
class SheetView;
class StatusBar;

/**
 * A Kolumn window, showing one workbook (one document per window, as in
 * Microsoft Excel).
 */
class MainWindow : public KMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

    KActionCollection *actionCollection() const
    {
        return m_actions;
    }

    /// Starts with a new, empty workbook.
    void newDocument();
    /// Opens @p url here if this window holds an untouched new workbook, otherwise in a new window.
    void openUrl(const QUrl &url);
    /// Shows the File ▸ Home page (Microsoft Excel's start screen).
    void showStartScreen();
    /// Offers to recover workbooks saved by AutoRecover before a crash.
    void offerRecovery();

    Document *document() const
    {
        return m_document;
    }

    static QList<MainWindow *> windows();

protected:
    bool queryClose() override;
    /// Asks to save unsaved changes; false if the user cancelled.
    bool confirmCloseDocument();
    void saveProperties(KConfigGroup &group) override;
    void readProperties(const KConfigGroup &group) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    bool event(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    // Setup (mainwindowactions.cpp)
    void setupActions();
    void setupRibbon();
    QAction *addAction(const QString &name,
                       const QString &text,
                       const QString &icon,
                       const QKeySequence &shortcut,
                       const std::function<void()> &slot,
                       const QString &toolTip = QString());
    QAction *action(const QString &name) const;
    QMenu *functionMenu(int category);
    void openCommandBar();

    // Document lifecycle (mainwindow.cpp)
    void bindDocument(Document *document);
    void setCurrentSheet(Sheet *sheet);
    void updateCaption();
    void updateActionsForCell();
    void updateFormulaBar();
    void updateStatusStatistics();
    void scheduleAccessibilityCheck();
    void showMessage(const QString &text, int type, const QList<QAction *> &actions = {});
    void applyDefaultFont();
    void writeAutoRecover();
    void removeAutoRecover();
    QString autoRecoverPath() const;

    void fileOpen();
    bool fileSave();
    bool fileSaveAs(DocumentIO::Format preferred = DocumentIO::Format::Unknown);
    void fileClose();
    void filePrint();
    void exportPdf();
    void showBackstage(bool show);
    /// Disconnects all receivers from a document that is about to be deleted.
    static void silenceDocument(Document *document);
    /// Switches to the workbook (after the File view has slid out).
    void showWorkspace();
    void showSettings();

    // Editing commands (mainwindowcommands.cpp)
    Sheet *sheet() const
    {
        return m_sheet;
    }
    QList<CellRange> selection() const;
    CellPosition activeCell() const;
    const CellFormat &activeFormat() const;
    void applyFormat(const std::function<void(CellFormat &)> &modifier, const QString &undoText);
    void applyBorders(const QString &mode, const CellBorder &line = CellBorder{CellBorder::Style::Thin, QColor()});
    void applyCellStyle(const QString &style);
    void setNumberFormat(const QString &code, const QString &undoText);
    void editCut();
    void editCopy();
    void editPaste(Clipboard::PasteMode mode = Clipboard::PasteMode::All, bool transpose = false);
    void editPasteSpecial();
    void formatPainter(bool sticky);
    void clearSelection(int mode);
    void fillDirection(int dRow, int dColumn);
    void autoFill(const CellRange &source, const CellRange &target);
    void fillSelectionWith(const QString &text);
    void autoSum(const QString &function);
    void insertFunction(const QString &name = QString());
    void insertRowsOrColumns(bool rows, bool insert);
    void insertOrDeleteCellsDialog(bool insert);
    void insertSheet();
    void deleteSheet(Sheet *sheet);
    void renameSheet(Sheet *sheet);
    void setTabColor(Sheet *sheet);
    void unhideSheet();
    void sheetContextMenu(Sheet *sheet, const QPoint &globalPos);
    void cellContextMenu(const QPoint &pos);
    void headerContextMenu(Qt::Orientation orientation, int section, const QPoint &globalPos);
    void freezePanes(int rows, int columns);
    void columnWidthDialog();
    void rowHeightDialog();
    void autoFitColumns(const QList<int> &columns);
    void autoFitRows();
    void hideRowsOrColumns(bool rows, bool hide);
    void mergeCells(int mode);
    void sortSelection(bool ascending);
    void customSort();
    /// The range a sort command applies to, and whether its first row holds headers.
    CellRange sortRange(bool *hasHeader) const;
    void toggleFilter();
    void showFilterMenu(int column, const QRect &cell);
    void customFilter(int column, int first, int second, bool matchAll);
    void showFilterResult();
    void removeDuplicates();
    void find();
    void findNext(bool backwards);
    void replace();
    FindReplaceDialog *findDialog();
    void replaceCellText(Sheet *sheet, const CellPosition &pos, const QString &text);
    void goTo(const QString &reference);
    void zoomDialog();
    void insertSymbol();
    void insertDateTime(bool time);
    void spellCheck();
    void checkAccessibility(bool showPane);
    void setPageSetup(const std::function<void(PageSetup &)> &modifier);
    void commitFormulaBar(const QString &text);
    void openFormatCells(int page);

    KActionCollection *m_actions;
    Document *m_document = nullptr;
    SheetModel *m_model = nullptr;
    Sheet *m_sheet = nullptr;

    QStackedWidget *m_central;
    QWidget *m_workspace;
    Ribbon *m_ribbon;
    TitleStrip *m_titleStrip;
    Backstage *m_backstage;
    WelcomeView *m_welcome;
    KMessageWidget *m_message;
    FormulaBar *m_formulaBar;
    SheetView *m_view;
    SheetTabBar *m_tabBar;
    StatusBar *m_statusBar;
    QDockWidget *m_accessibilityDock = nullptr;
    AccessibilityPane *m_accessibilityPane = nullptr;

    KRecentFilesAction *m_recentFiles;
    KFontAction *m_fontAction;
    KFontSizeAction *m_fontSizeAction;
    QComboBox *m_numberFormatBox = nullptr;
    ColorButton *m_fillButton = nullptr;
    ColorButton *m_fontColorButton = nullptr;
    QActionGroup *m_horizontalGroup;
    QActionGroup *m_verticalGroup;

    // Clipboard state
    Sheet *m_cutSheet = nullptr;
    CellRange m_cutRange;

    // Format painter
    std::optional<CellFormat> m_painterFormat;
    bool m_painterSticky = false;

    // Find
    FindReplaceDialog *m_findDialog = nullptr;

    QHash<QAction *, std::function<bool(Sheet *)>> m_sheetToggles;

    QTimer m_autoRecoverTimer;
    QTimer m_accessibilityTimer;
    bool m_updatingUi = false;
};

#endif // MAINWINDOW_H
