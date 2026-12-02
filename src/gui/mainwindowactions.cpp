/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

// Action and ribbon setup of MainWindow. The ribbon mirrors Microsoft Excel's tabs,
// groups and button names; every button is backed by a QAction in the
// window's KActionCollection, so all commands can be searched (Alt+Q, via
// KCommandBar) and their shortcuts changed in the standard KDE dialog.

#include "mainwindow.h"

#include "colorschemes.h"
#include "config-kolumn.h"
#include "core/formula/evaluator.h"
#include "core/numberformat.h"
#include "core/workbook.h"
#include "dialogs/insertfunctiondialog.h"
#include "document.h"
#include "formulabar.h"
#include "kolumnsettings.h"
#include "ribbon/colorbutton.h"
#include "ribbon/ribbon.h"
#include "ribbon/ribbongroup.h"
#include "sheetmodel.h"
#include "sheetview.h"

#include <KActionCollection>
#include <KActionMenu>
#include <KCommandBar>
#include <KFontAction>
#include <KFontSizeAction>
#include <KHelpClient>
#include <KHelpMenu>
#include <KLocalizedString>
#include <KRecentFilesAction>
#include <KShortcutsDialog>
#include <KStandardAction>
#include <KToggleAction>
#include <KToggleFullScreenAction>

#include <QActionGroup>
#include <QApplication>
#include <QComboBox>
#include <QLineEdit>
#include <QMenu>
#include <QToolButton>
#include <QUndoStack>

namespace
{
QIcon themeIcon(const QString &name, const QString &fallback = QString())
{
    // Always resolve through the current icon theme so custom themes apply.
    return fallback.isEmpty() ? QIcon::fromTheme(name) : QIcon::fromTheme(name, QIcon::fromTheme(fallback));
}
}

QAction *MainWindow::addAction(const QString &name,
                               const QString &text,
                               const QString &icon,
                               const QKeySequence &shortcut,
                               const std::function<void()> &slot,
                               const QString &toolTip)
{
    auto *a = new QAction(this);
    a->setText(text);
    if (!icon.isEmpty()) {
        a->setIcon(themeIcon(icon));
    }
    if (!toolTip.isEmpty()) {
        a->setToolTip(toolTip);
    }
    m_actions->addAction(name, a);
    if (!shortcut.isEmpty()) {
        m_actions->setDefaultShortcut(a, shortcut);
    }
    if (slot) {
        connect(a, &QAction::triggered, this, [slot] {
            slot();
        });
    }
    return a;
}

QAction *MainWindow::action(const QString &name) const
{
    return m_actions->action(name);
}

void MainWindow::setupActions()
{
    // ---- File ----
    KStandardAction::openNew(this, &MainWindow::newDocument, m_actions)->setText(i18nc("@action", "&New Workbook"));
    // New opens a new window, as in Microsoft Excel.
    disconnect(action(QStringLiteral("file_new")), nullptr, this, nullptr);
    connect(action(QStringLiteral("file_new")), &QAction::triggered, this, [] {
        auto *window = new MainWindow;
        window->newDocument();
        window->show();
    });
    KStandardAction::open(this, &MainWindow::fileOpen, m_actions);
    m_recentFiles = KStandardAction::openRecent(this, &MainWindow::openUrl, m_actions);
    m_recentFiles->loadEntries(KSharedConfig::openConfig()->group(QStringLiteral("Recent Files")));
    KStandardAction::save(this, &MainWindow::fileSave, m_actions);
    QAction *saveAs = KStandardAction::saveAs(
        this,
        [this] {
            fileSaveAs();
        },
        m_actions);
    m_actions->setDefaultShortcuts(saveAs, {QKeySequence(Qt::Key_F12), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_S)});
    KStandardAction::print(this, &MainWindow::filePrint, m_actions);
    KStandardAction::close(this, &MainWindow::fileClose, m_actions);
    KStandardAction::quit(qApp, &QApplication::closeAllWindows, m_actions);
    addAction(QStringLiteral("file_export_pdf"), i18nc("@action", "Export as &PDF…"), QStringLiteral("application-pdf"), {}, [this] {
        exportPdf();
    });
    KStandardAction::preferences(this, &MainWindow::showSettings, m_actions)->setText(i18nc("@action", "&Options…"));
    KStandardAction::keyBindings(
        this,
        [this] {
            KShortcutsDialog::showDialog(m_actions, KShortcutsEditor::LetterShortcutsAllowed, this);
        },
        m_actions);
    m_actions->addAction(QStringLiteral("colorscheme_menu"), ColorSchemes::instance()->createMenu(m_actions));

    // ---- Edit ----
    KStandardAction::undo(
        this,
        [this] {
            m_view->commitEditing();
            m_document->workbook()->undoStack()->undo();
        },
        m_actions);
    QAction *redo = KStandardAction::redo(
        this,
        [this] {
            m_document->workbook()->undoStack()->redo();
        },
        m_actions);
    m_actions->setDefaultShortcuts(redo, {QKeySequence(Qt::CTRL | Qt::Key_Y), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Z)});
    KStandardAction::cut(this, &MainWindow::editCut, m_actions);
    KStandardAction::copy(this, &MainWindow::editCopy, m_actions);
    KStandardAction::paste(
        this,
        [this] {
            editPaste();
        },
        m_actions);
    addAction(QStringLiteral("edit_paste_special"),
              i18nc("@action", "Paste &Special…"),
              QStringLiteral("edit-paste"),
              QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_V),
              [this] {
                  editPasteSpecial();
              });
    addAction(QStringLiteral("edit_paste_values"), i18nc("@action", "Paste &Values"), QStringLiteral("edit-paste"), {}, [this] {
        editPaste(Clipboard::PasteMode::Values);
    });
    addAction(QStringLiteral("edit_paste_formulas"), i18nc("@action", "Paste &Formulas"), QStringLiteral("code-function"), {}, [this] {
        editPaste(Clipboard::PasteMode::Formulas);
    });
    addAction(QStringLiteral("edit_paste_formatting"), i18nc("@action", "Paste Forma&tting"), QStringLiteral("draw-brush"), {}, [this] {
        editPaste(Clipboard::PasteMode::Formats);
    });
    addAction(QStringLiteral("edit_paste_transpose"), i18nc("@action", "Paste &Transposed"), QStringLiteral("transform-rotate"), {}, [this] {
        editPaste(Clipboard::PasteMode::All, true);
    });
    QAction *painter = addAction(
        QStringLiteral("format_painter"),
        i18nc("@action", "Format Painter"),
        QStringLiteral("draw-brush"),
        {},
        nullptr,
        i18nc("@info:tooltip", "Format Painter: copy the formatting of the selection and apply it to other cells. Double-click to apply it several times."));
    painter->setCheckable(true);
    connect(painter, &QAction::triggered, this, [this](bool on) {
        if (on) {
            formatPainter(false);
        } else {
            m_painterFormat.reset();
        }
    });
    KStandardAction::selectAll(
        this,
        [this] {
            m_view->selectAll();
        },
        m_actions);
    KStandardAction::find(this, &MainWindow::find, m_actions);
    KStandardAction::findNext(
        this,
        [this] {
            findNext(false);
        },
        m_actions);
    KStandardAction::findPrev(
        this,
        [this] {
            findNext(true);
        },
        m_actions);
    QAction *replaceAction = KStandardAction::replace(this, &MainWindow::replace, m_actions);
    m_actions->setDefaultShortcut(replaceAction, QKeySequence(Qt::CTRL | Qt::Key_H));
    QAction *gotoAction = addAction(QStringLiteral("edit_goto"), i18nc("@action", "&Go To…"), QStringLiteral("go-jump"), QKeySequence(Qt::Key_F5), [this] {
        m_formulaBar->focusNameBox();
    });
    m_actions->setDefaultShortcuts(gotoAction, {QKeySequence(Qt::Key_F5), QKeySequence(Qt::CTRL | Qt::Key_G)});

    addAction(QStringLiteral("edit_clear_all"), i18nc("@action", "Clear &All"), QStringLiteral("edit-clear-all"), {}, [this] {
        clearSelection(0);
    });
    addAction(QStringLiteral("edit_clear_formats"), i18nc("@action", "Clear &Formats"), QStringLiteral("edit-clear"), {}, [this] {
        clearSelection(2);
    });
    addAction(QStringLiteral("edit_clear_contents"), i18nc("@action", "Clear &Contents"), QStringLiteral("edit-delete"), {}, [this] {
        clearSelection(1);
    });
    addAction(QStringLiteral("edit_fill_down"), i18nc("@action", "Fill &Down"), QStringLiteral("go-down"), QKeySequence(Qt::CTRL | Qt::Key_D), [this] {
        fillDirection(1, 0);
    });
    addAction(QStringLiteral("edit_fill_right"), i18nc("@action", "Fill &Right"), QStringLiteral("go-next"), QKeySequence(Qt::CTRL | Qt::Key_R), [this] {
        fillDirection(0, 1);
    });
    addAction(QStringLiteral("edit_fill_up"), i18nc("@action", "Fill &Up"), QStringLiteral("go-up"), {}, [this] {
        fillDirection(-1, 0);
    });
    addAction(QStringLiteral("edit_fill_left"), i18nc("@action", "Fill &Left"), QStringLiteral("go-previous"), {}, [this] {
        fillDirection(0, -1);
    });

    // ---- Font ----
    m_fontAction = new KFontAction(i18nc("@action", "Font"), this);
    m_fontAction->setToolTip(i18nc("@info:tooltip", "Font (Ctrl+Shift+P)"));
    m_actions->addAction(QStringLiteral("format_font"), m_fontAction);
    connect(m_fontAction, &KFontAction::textTriggered, this, [this](const QString &family) {
        if (m_updatingUi) {
            return;
        }
        const QString defaultFamily = m_model->defaultFont().family();
        applyFormat(
            [family, defaultFamily](CellFormat &f) {
                f.fontFamily = family == defaultFamily ? QString() : family;
            },
            i18nc("@action undo text", "Font"));
        m_view->setFocus();
    });
    m_fontSizeAction = new KFontSizeAction(i18nc("@action", "Font Size"), this);
    m_actions->addAction(QStringLiteral("format_font_size"), m_fontSizeAction);
    connect(m_fontSizeAction, &KFontSizeAction::fontSizeChanged, this, [this](qreal size) {
        if (m_updatingUi) {
            return;
        }
        applyFormat(
            [size](CellFormat &f) {
                f.fontSize = size;
            },
            i18nc("@action undo text", "Font Size"));
        m_view->setFocus();
    });
    auto growFont = [this](double factor) {
        const double current = activeFormat().fontSize > 0 ? activeFormat().fontSize : m_model->defaultFont().pointSizeF();
        // Microsoft Excel steps through its standard size list.
        static const QList<double> sizes = {8, 9, 10, 11, 12, 14, 16, 18, 20, 22, 24, 26, 28, 36, 48, 72};
        double next = current;
        if (factor > 1) {
            for (double s : sizes) {
                if (s > current) {
                    next = s;
                    break;
                }
            }
        } else {
            for (auto it = sizes.crbegin(); it != sizes.crend(); ++it) {
                if (*it < current) {
                    next = *it;
                    break;
                }
            }
        }
        applyFormat(
            [next](CellFormat &f) {
                f.fontSize = next;
            },
            i18nc("@action undo text", "Font Size"));
    };
    addAction(QStringLiteral("format_font_grow"),
              i18nc("@action", "Increase Font Size"),
              QStringLiteral("format-font-size-more"),
              QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Greater),
              [growFont] {
                  growFont(2);
              });
    addAction(QStringLiteral("format_font_shrink"),
              i18nc("@action", "Decrease Font Size"),
              QStringLiteral("format-font-size-less"),
              QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Less),
              [growFont] {
                  growFont(0.5);
              });

    auto toggleFormat = [this](const QString &name, const QString &text, const QString &icon, const QList<QKeySequence> &shortcuts, bool CellFormat::*field) {
        auto *a = new KToggleAction(themeIcon(icon), text, this);
        m_actions->addAction(name, a);
        m_actions->setDefaultShortcuts(a, shortcuts);
        connect(a, &QAction::triggered, this, [this, field, text](bool on) {
            applyFormat(
                [field, on](CellFormat &f) {
                    f.*field = on;
                },
                text);
        });
        return a;
    };
    toggleFormat(QStringLiteral("format_bold"),
                 i18nc("@action", "Bold"),
                 QStringLiteral("format-text-bold"),
                 {QKeySequence(Qt::CTRL | Qt::Key_B), QKeySequence(Qt::CTRL | Qt::Key_2)},
                 &CellFormat::bold);
    toggleFormat(QStringLiteral("format_italic"),
                 i18nc("@action", "Italic"),
                 QStringLiteral("format-text-italic"),
                 {QKeySequence(Qt::CTRL | Qt::Key_I), QKeySequence(Qt::CTRL | Qt::Key_3)},
                 &CellFormat::italic);
    toggleFormat(QStringLiteral("format_strikethrough"),
                 i18nc("@action", "Strikethrough"),
                 QStringLiteral("format-text-strikethrough"),
                 {QKeySequence(Qt::CTRL | Qt::Key_5)},
                 &CellFormat::strikeOut);
    {
        auto *underline = new KToggleAction(themeIcon(QStringLiteral("format-text-underline")), i18nc("@action", "Underline"), this);
        m_actions->addAction(QStringLiteral("format_underline"), underline);
        m_actions->setDefaultShortcuts(underline, {QKeySequence(Qt::CTRL | Qt::Key_U), QKeySequence(Qt::CTRL | Qt::Key_4)});
        connect(underline, &QAction::triggered, this, [this](bool on) {
            applyFormat(
                [on](CellFormat &f) {
                    f.underline = on ? CellFormat::Underline::Single : CellFormat::Underline::None;
                },
                i18nc("@action undo text", "Underline"));
        });
        addAction(QStringLiteral("format_underline_double"), i18nc("@action", "Double Underline"), QStringLiteral("format-text-underline"), {}, [this] {
            applyFormat(
                [](CellFormat &f) {
                    f.underline = CellFormat::Underline::Double;
                },
                i18nc("@action undo text", "Double Underline"));
        });
    }

    // Borders
    const QList<std::tuple<QString, QString, QString, QString, QKeySequence>> borders = {
        {QStringLiteral("bottom"), i18nc("@action border", "Bottom Border"), QStringLiteral("format-border-set-bottom"), QString(), {}},
        {QStringLiteral("top"), i18nc("@action border", "Top Border"), QStringLiteral("format-border-set-top"), QString(), {}},
        {QStringLiteral("left"), i18nc("@action border", "Left Border"), QStringLiteral("format-border-set-left"), QString(), {}},
        {QStringLiteral("right"), i18nc("@action border", "Right Border"), QStringLiteral("format-border-set-right"), QString(), {}},
        {QStringLiteral("none"),
         i18nc("@action border", "No Border"),
         QStringLiteral("format-border-set-none"),
         QString(),
         QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Underscore)},
        {QStringLiteral("all"), i18nc("@action border", "All Borders"), QStringLiteral("format-border-set-all"), QString(), {}},
        {QStringLiteral("outside"),
         i18nc("@action border", "Outside Borders"),
         QStringLiteral("format-border-set-external"),
         QString(),
         QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Ampersand)},
        {QStringLiteral("thick_outside"), i18nc("@action border", "Thick Outside Borders"), QStringLiteral("format-border-set-external"), QString(), {}},
        {QStringLiteral("bottom_double"), i18nc("@action border", "Bottom Double Border"), QStringLiteral("format-border-set-bottom"), QString(), {}},
        {QStringLiteral("thick_bottom"), i18nc("@action border", "Thick Bottom Border"), QStringLiteral("format-border-set-bottom"), QString(), {}},
        {QStringLiteral("top_bottom"), i18nc("@action border", "Top and Bottom Border"), QStringLiteral("format-border-set-top"), QString(), {}},
        {QStringLiteral("inside"), i18nc("@action border", "Inside Borders"), QStringLiteral("format-border-set-internal"), QString(), {}},
    };
    for (const auto &[mode, text, icon, unused, shortcut] : borders) {
        Q_UNUSED(unused)
        const QString m = mode;
        addAction(QStringLiteral("format_border_") + mode, text, icon, shortcut, [this, m] {
            applyBorders(m);
        });
    }

    // ---- Alignment ----
    m_verticalGroup = new QActionGroup(this);
    m_horizontalGroup = new QActionGroup(this);
    m_horizontalGroup->setExclusionPolicy(QActionGroup::ExclusionPolicy::ExclusiveOptional);
    m_verticalGroup->setExclusionPolicy(QActionGroup::ExclusionPolicy::ExclusiveOptional);
    auto alignAction =
        [this](const QString &name, const QString &text, const QString &icon, QActionGroup *group, const std::function<void(CellFormat &, bool)> &apply) {
            auto *a = new KToggleAction(themeIcon(icon), text, this);
            m_actions->addAction(name, a);
            group->addAction(a);
            connect(a, &QAction::triggered, this, [this, apply, text](bool on) {
                applyFormat(
                    [apply, on](CellFormat &f) {
                        apply(f, on);
                    },
                    text);
            });
            return a;
        };
    using H = CellFormat::HorizontalAlignment;
    using V = CellFormat::VerticalAlignment;
    alignAction(QStringLiteral("format_align_top"),
                i18nc("@action", "Top Align"),
                QStringLiteral("format-align-vertical-top"),
                m_verticalGroup,
                [](CellFormat &f, bool on) {
                    f.verticalAlignment = on ? V::Top : V::Bottom;
                });
    alignAction(QStringLiteral("format_align_middle"),
                i18nc("@action", "Middle Align"),
                QStringLiteral("format-align-vertical-center"),
                m_verticalGroup,
                [](CellFormat &f, bool on) {
                    f.verticalAlignment = on ? V::Center : V::Bottom;
                });
    alignAction(QStringLiteral("format_align_bottom"),
                i18nc("@action", "Bottom Align"),
                QStringLiteral("format-align-vertical-bottom"),
                m_verticalGroup,
                [](CellFormat &f, bool) {
                    f.verticalAlignment = V::Bottom;
                });
    alignAction(QStringLiteral("format_align_left"),
                i18nc("@action", "Align Left"),
                QStringLiteral("format-justify-left"),
                m_horizontalGroup,
                [](CellFormat &f, bool on) {
                    f.horizontalAlignment = on ? H::Left : H::General;
                });
    alignAction(QStringLiteral("format_align_center"),
                i18nc("@action", "Center"),
                QStringLiteral("format-justify-center"),
                m_horizontalGroup,
                [](CellFormat &f, bool on) {
                    f.horizontalAlignment = on ? H::Center : H::General;
                });
    alignAction(QStringLiteral("format_align_right"),
                i18nc("@action", "Align Right"),
                QStringLiteral("format-justify-right"),
                m_horizontalGroup,
                [](CellFormat &f, bool on) {
                    f.horizontalAlignment = on ? H::Right : H::General;
                });
    {
        auto *wrap = new KToggleAction(themeIcon(QStringLiteral("text-wrap"), QStringLiteral("format-justify-fill")), i18nc("@action", "Wrap Text"), this);
        m_actions->addAction(QStringLiteral("format_wrap"), wrap);
        connect(wrap, &QAction::triggered, this, [this](bool on) {
            applyFormat(
                [on](CellFormat &f) {
                    f.wrapText = on;
                },
                i18nc("@action undo text", "Wrap Text"));
            m_view->applyLayout();
        });
    }
    addAction(QStringLiteral("format_indent_less"),
              i18nc("@action", "Decrease Indent"),
              QStringLiteral("format-indent-less"),
              QKeySequence(Qt::CTRL | Qt::ALT | Qt::SHIFT | Qt::Key_Tab),
              [this] {
                  applyFormat(
                      [](CellFormat &f) {
                          f.indent = std::max(0, f.indent - 1);
                      },
                      i18nc("@action undo text", "Decrease Indent"));
              });
    addAction(QStringLiteral("format_indent_more"),
              i18nc("@action", "Increase Indent"),
              QStringLiteral("format-indent-more"),
              QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_Tab),
              [this] {
                  applyFormat(
                      [](CellFormat &f) {
                          f.indent = std::min(15, f.indent + 1);
                          if (f.horizontalAlignment == CellFormat::HorizontalAlignment::General) {
                              f.horizontalAlignment = CellFormat::HorizontalAlignment::Left;
                          }
                      },
                      i18nc("@action undo text", "Increase Indent"));
              });
    auto rotation = [this](const QString &name, const QString &text, const QString &icon, int degrees) {
        addAction(name, text, icon, {}, [this, degrees, text] {
            applyFormat(
                [degrees](CellFormat &f) {
                    f.rotation = f.rotation == degrees ? 0 : degrees;
                },
                text);
            m_view->applyLayout();
        });
    };
    rotation(QStringLiteral("format_rotate_ccw"), i18nc("@action", "Angle Counterclockwise"), QStringLiteral("object-rotate-left"), 45);
    rotation(QStringLiteral("format_rotate_cw"), i18nc("@action", "Angle Clockwise"), QStringLiteral("object-rotate-right"), -45);
    rotation(QStringLiteral("format_vertical_text"), i18nc("@action", "Vertical Text"), QStringLiteral("format-text-direction-vertical"), 255);
    rotation(QStringLiteral("format_rotate_up"), i18nc("@action", "Rotate Text Up"), QStringLiteral("format-text-direction-vertical"), 90);
    rotation(QStringLiteral("format_rotate_down"), i18nc("@action", "Rotate Text Down"), QStringLiteral("format-text-direction-vertical"), -90);

    {
        auto *merge = new KToggleAction(themeIcon(QStringLiteral("edit-table-cell-merge"), QStringLiteral("table")), i18nc("@action", "Merge && Center"), this);
        m_actions->addAction(QStringLiteral("format_merge_center"), merge);
        connect(merge, &QAction::triggered, this, [this] {
            mergeCells(0);
        });
        addAction(QStringLiteral("format_merge_across"), i18nc("@action", "Merge Across"), QStringLiteral("edit-table-cell-merge"), {}, [this] {
            mergeCells(1);
        });
        addAction(QStringLiteral("format_merge"), i18nc("@action", "Merge Cells"), QStringLiteral("edit-table-cell-merge"), {}, [this] {
            mergeCells(2);
        });
        addAction(QStringLiteral("format_unmerge"), i18nc("@action", "Unmerge Cells"), QStringLiteral("edit-table-cell-split"), {}, [this] {
            mergeCells(3);
        });
    }

    // ---- Number ----
    const QLocale locale;
    addAction(QStringLiteral("format_number_accounting"), i18nc("@action", "Accounting Number Format"), QStringLiteral("format-currency"), {}, [this] {
        setNumberFormat(NumberFormat::accountingCode(QLocale()), i18nc("@action undo text", "Accounting Number Format"));
    });
    addAction(QStringLiteral("format_number_currency"),
              i18nc("@action", "Currency"),
              QStringLiteral("format-currency"),
              QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Dollar),
              [this] {
                  setNumberFormat(NumberFormat::currencyCode(QLocale()), i18nc("@action undo text", "Currency"));
              });
    addAction(QStringLiteral("format_number_percent"),
              i18nc("@action", "Percent Style"),
              QStringLiteral("format-number-percent"),
              QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Percent),
              [this] {
                  setNumberFormat(NumberFormat::percentCode(0), i18nc("@action undo text", "Percent Style"));
              });
    addAction(QStringLiteral("format_number_comma"),
              i18nc("@action", "Comma Style"),
              QStringLiteral("format-precision-more"),
              QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Exclam),
              [this] {
                  setNumberFormat(NumberFormat::numberCode(2, true), i18nc("@action undo text", "Comma Style"));
              });
    addAction(QStringLiteral("format_number_general"), i18nc("@action", "General"), QString(), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_AsciiTilde), [this] {
        setNumberFormat(QStringLiteral("General"), i18nc("@action undo text", "General"));
    });
    addAction(QStringLiteral("format_number_date"),
              i18nc("@action", "Short Date"),
              QStringLiteral("view-calendar-day"),
              QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_NumberSign),
              [this] {
                  setNumberFormat(NumberFormat::shortDateCode(QLocale()), i18nc("@action undo text", "Short Date"));
              });
    addAction(QStringLiteral("format_number_time"),
              i18nc("@action", "Time"),
              QStringLiteral("chronometer"),
              QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_At),
              [this] {
                  setNumberFormat(NumberFormat::timeCode(QLocale()), i18nc("@action undo text", "Time"));
              });
    addAction(QStringLiteral("format_decimal_more"), i18nc("@action", "Increase Decimal"), QStringLiteral("format-precision-more"), {}, [this] {
        const QString code = NumberFormat::adjustDecimals(activeFormat().numberFormat, 1);
        setNumberFormat(code, i18nc("@action undo text", "Increase Decimal"));
    });
    addAction(QStringLiteral("format_decimal_less"), i18nc("@action", "Decrease Decimal"), QStringLiteral("format-precision-less"), {}, [this] {
        const QString code = NumberFormat::adjustDecimals(activeFormat().numberFormat, -1);
        setNumberFormat(code, i18nc("@action undo text", "Decrease Decimal"));
    });

    // ---- Cells ----
    addAction(QStringLiteral("format_cells"),
              i18nc("@action", "Format &Cells…"),
              QStringLiteral("tool_cellformatting"),
              QKeySequence(Qt::CTRL | Qt::Key_1),
              [this] {
                  openFormatCells(-1);
              });
    addAction(QStringLiteral("insert_cells"),
              i18nc("@action", "&Insert Cells…"),
              QStringLiteral("insertcell"),
              QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Plus),
              [this] {
                  insertOrDeleteCellsDialog(true);
              });
    addAction(QStringLiteral("delete_cells"), i18nc("@action", "&Delete Cells…"), QStringLiteral("removecell"), QKeySequence(Qt::CTRL | Qt::Key_Minus), [this] {
        insertOrDeleteCellsDialog(false);
    });
    addAction(QStringLiteral("insert_rows"), i18nc("@action", "Insert Sheet &Rows"), QStringLiteral("edit-table-insert-row-above"), {}, [this] {
        insertRowsOrColumns(true, true);
    });
    addAction(QStringLiteral("insert_columns"), i18nc("@action", "Insert Sheet &Columns"), QStringLiteral("edit-table-insert-column-left"), {}, [this] {
        insertRowsOrColumns(false, true);
    });
    addAction(QStringLiteral("delete_rows"), i18nc("@action", "Delete Sheet &Rows"), QStringLiteral("edit-table-delete-row"), {}, [this] {
        insertRowsOrColumns(true, false);
    });
    addAction(QStringLiteral("delete_columns"), i18nc("@action", "Delete Sheet &Columns"), QStringLiteral("edit-table-delete-column"), {}, [this] {
        insertRowsOrColumns(false, false);
    });
    addAction(QStringLiteral("insert_sheet"), i18nc("@action", "Insert &Sheet"), QStringLiteral("document-new"), QKeySequence(Qt::SHIFT | Qt::Key_F11), [this] {
        insertSheet();
    });
    addAction(QStringLiteral("delete_sheet"), i18nc("@action", "Delete Sh&eet"), QStringLiteral("edit-delete"), {}, [this] {
        deleteSheet(m_sheet);
    });
    addAction(QStringLiteral("rename_sheet"), i18nc("@action", "&Rename Sheet"), QStringLiteral("edit-rename"), {}, [this] {
        renameSheet(m_sheet);
    });
    addAction(QStringLiteral("sheet_tab_color"), i18nc("@action", "&Tab Color…"), QStringLiteral("color-picker"), {}, [this] {
        setTabColor(m_sheet);
    });
    addAction(QStringLiteral("hide_sheet"), i18nc("@action", "&Hide Sheet"), QStringLiteral("view-hidden"), {}, [this] {
        m_document->workbook()->setSheetHidden(m_sheet, true);
    });
    addAction(QStringLiteral("unhide_sheet"), i18nc("@action", "&Unhide Sheet…"), QStringLiteral("view-visible"), {}, [this] {
        unhideSheet();
    });
    addAction(QStringLiteral("row_height"), i18nc("@action", "Row &Height…"), QStringLiteral("gnumeric-row-size"), {}, [this] {
        rowHeightDialog();
    });
    addAction(QStringLiteral("autofit_rows"), i18nc("@action", "AutoFit Row Height"), QStringLiteral("gnumeric-row-size"), {}, [this] {
        autoFitRows();
    });
    addAction(QStringLiteral("column_width"), i18nc("@action", "Column &Width…"), QStringLiteral("gnumeric-column-size"), {}, [this] {
        columnWidthDialog();
    });
    addAction(QStringLiteral("autofit_columns"), i18nc("@action", "AutoFit Column Width"), QStringLiteral("gnumeric-column-size"), {}, [this] {
        QList<int> columns;
        for (const CellRange &r : selection()) {
            for (int c = r.left; c <= r.right && columns.size() < 1000; ++c) {
                columns.append(c);
            }
        }
        autoFitColumns(columns);
    });
    addAction(QStringLiteral("hide_rows"), i18nc("@action", "Hide &Rows"), QStringLiteral("hide_table_row"), QKeySequence(Qt::CTRL | Qt::Key_9), [this] {
        hideRowsOrColumns(true, true);
    });
    addAction(QStringLiteral("unhide_rows"),
              i18nc("@action", "Unhide R&ows"),
              QStringLiteral("show_table_row"),
              QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_ParenLeft),
              [this] {
                  hideRowsOrColumns(true, false);
              });
    addAction(QStringLiteral("hide_columns"),
              i18nc("@action", "Hide &Columns"),
              QStringLiteral("hide_table_column"),
              QKeySequence(Qt::CTRL | Qt::Key_0),
              [this] {
                  hideRowsOrColumns(false, true);
              });
    addAction(QStringLiteral("unhide_columns"), i18nc("@action", "Unhide Co&lumns"), QStringLiteral("show_table_column"), {}, [this] {
        hideRowsOrColumns(false, false);
    });

    // ---- Editing ----
    QAction *sum =
        addAction(QStringLiteral("autosum"), i18nc("@action", "AutoSum"), QStringLiteral("gnumeric-autosum"), QKeySequence(Qt::ALT | Qt::Key_Equal), [this] {
            autoSum(QStringLiteral("SUM"));
        });
    sum->setIcon(themeIcon(QStringLiteral("gnumeric-autosum"), QStringLiteral("black_sum")));
    sum->setToolTip(i18nc("@info:tooltip", "AutoSum (Alt+=): add up the numbers above or to the left of the selected cell"));
    for (const auto &[name, function, text] : {std::tuple{QStringLiteral("autosum_average"), QStringLiteral("AVERAGE"), i18nc("@action autosum", "Average")},
                                               std::tuple{QStringLiteral("autosum_count"), QStringLiteral("COUNT"), i18nc("@action autosum", "Count Numbers")},
                                               std::tuple{QStringLiteral("autosum_max"), QStringLiteral("MAX"), i18nc("@action autosum", "Max")},
                                               std::tuple{QStringLiteral("autosum_min"), QStringLiteral("MIN"), i18nc("@action autosum", "Min")}}) {
        const QString fn = function;
        addAction(name, text, QString(), {}, [this, fn] {
            autoSum(fn);
        });
    }
    addAction(QStringLiteral("sort_ascending"), i18nc("@action", "Sort A to Z"), QStringLiteral("view-sort-ascending"), {}, [this] {
        sortSelection(true);
    });
    addAction(QStringLiteral("sort_descending"), i18nc("@action", "Sort Z to A"), QStringLiteral("view-sort-descending"), {}, [this] {
        sortSelection(false);
    });
    addAction(QStringLiteral("sort_custom"), i18nc("@action", "Custom &Sort…"), QStringLiteral("view-sort"), {}, [this] {
        customSort();
    });
    {
        auto *filter = new KToggleAction(themeIcon(QStringLiteral("view-filter")), i18nc("@action", "&Filter"), this);
        filter->setToolTip(i18nc("@info:tooltip", "Filter (Ctrl+Shift+L): turn filtering on or off for the selected cells"));
        m_actions->addAction(QStringLiteral("filter"), filter);
        m_actions->setDefaultShortcut(filter, QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_L));
        connect(filter, &QAction::triggered, this, [this] {
            toggleFilter();
        });
        m_sheetToggles.insert(filter, [](Sheet *s) {
            return s->autoFilter().isValid();
        });
    }
    addAction(
        QStringLiteral("filter_clear"),
        i18nc("@action clear the filter", "&Clear"),
        QStringLiteral("edit-clear"),
        {},
        [this] {
            m_view->commitEditing();
            m_document->workbook()->clearFilters(m_sheet);
        },
        i18nc("@info:tooltip", "Clear the filter and show all rows"));
    addAction(
        QStringLiteral("filter_reapply"),
        i18nc("@action filter again", "Reappl&y"),
        QStringLiteral("view-refresh"),
        {},
        [this] {
            m_view->commitEditing();
            m_document->workbook()->reapplyFilter(m_sheet);
            showFilterResult();
        },
        i18nc("@info:tooltip", "Filter again, so that changed cells are taken into account"));
    addAction(QStringLiteral("remove_duplicates"), i18nc("@action", "Remove Duplicates"), QStringLiteral("edit-clear-list"), {}, [this] {
        removeDuplicates();
    });

    // ---- Styles ----
    const QList<QPair<QString, QString>> styles = {
        {QStringLiteral("normal"), i18nc("@action cell style", "Normal")},
        {QStringLiteral("good"), i18nc("@action cell style", "Good")},
        {QStringLiteral("bad"), i18nc("@action cell style", "Bad")},
        {QStringLiteral("neutral"), i18nc("@action cell style", "Neutral")},
        {QStringLiteral("title"), i18nc("@action cell style", "Title")},
        {QStringLiteral("heading1"), i18nc("@action cell style", "Heading 1")},
        {QStringLiteral("heading2"), i18nc("@action cell style", "Heading 2")},
        {QStringLiteral("heading3"), i18nc("@action cell style", "Heading 3")},
        {QStringLiteral("heading4"), i18nc("@action cell style", "Heading 4")},
        {QStringLiteral("total"), i18nc("@action cell style", "Total")},
        {QStringLiteral("input"), i18nc("@action cell style", "Input")},
        {QStringLiteral("output"), i18nc("@action cell style", "Output")},
        {QStringLiteral("calculation"), i18nc("@action cell style", "Calculation")},
        {QStringLiteral("note"), i18nc("@action cell style", "Note")},
    };
    for (const auto &s : styles) {
        const QString id = s.first;
        addAction(QStringLiteral("cell_style_") + id, s.second, QString(), {}, [this, id] {
            applyCellStyle(id);
        });
    }

    // ---- Insert ----
    addAction(QStringLiteral("insert_function"),
              i18nc("@action", "Insert &Function…"),
              QStringLiteral("quickopen-function"),
              QKeySequence(Qt::SHIFT | Qt::Key_F3),
              [this] {
                  insertFunction();
              });
    addAction(QStringLiteral("insert_symbol"), i18nc("@action", "&Symbol…"), QStringLiteral("character-set"), {}, [this] {
        insertSymbol();
    });
    addAction(QStringLiteral("insert_date"),
              i18nc("@action", "Insert Current &Date"),
              QStringLiteral("view-calendar-day"),
              QKeySequence(Qt::CTRL | Qt::Key_Semicolon),
              [this] {
                  insertDateTime(false);
              });
    addAction(QStringLiteral("insert_time"),
              i18nc("@action", "Insert Current &Time"),
              QStringLiteral("chronometer"),
              QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Colon),
              [this] {
                  insertDateTime(true);
              });

    // ---- Page Layout ----
    auto margins = [this](const QString &name, const QString &text, QMarginsF m) {
        addAction(name, text, QStringLiteral("distribute-horizontal-page-symbolic"), {}, [this, m] {
            setPageSetup([m](PageSetup &p) {
                p.margins = m;
            });
        });
    };
    margins(QStringLiteral("margins_normal"), i18nc("@action page margins", "Normal"), QMarginsF(0.7, 0.75, 0.7, 0.75));
    margins(QStringLiteral("margins_wide"), i18nc("@action page margins", "Wide"), QMarginsF(1.0, 1.0, 1.0, 1.0));
    margins(QStringLiteral("margins_narrow"), i18nc("@action page margins", "Narrow"), QMarginsF(0.25, 0.75, 0.25, 0.75));
    addAction(QStringLiteral("orientation_portrait"), i18nc("@action", "Portrait"), QStringLiteral("page-simple"), {}, [this] {
        setPageSetup([](PageSetup &p) {
            p.orientation = QPageLayout::Portrait;
        });
    });
    addAction(QStringLiteral("orientation_landscape"), i18nc("@action", "Landscape"), QStringLiteral("page-simple"), {}, [this] {
        setPageSetup([](PageSetup &p) {
            p.orientation = QPageLayout::Landscape;
        });
    });
    for (const QString &paper : {QStringLiteral("A4"), QStringLiteral("Letter"), QStringLiteral("Legal"), QStringLiteral("A3"), QStringLiteral("A5")}) {
        addAction(QStringLiteral("paper_") + paper.toLower(), paper, QString(), {}, [this, paper] {
            setPageSetup([paper](PageSetup &p) {
                p.paperSize = paper;
            });
        });
    }
    addAction(QStringLiteral("print_area_set"), i18nc("@action", "Set Print Area"), QString(), {}, [this] {
        const CellRange r = m_view->activeRange();
        setPageSetup([r](PageSetup &p) {
            p.printArea = r;
        });
    });
    addAction(QStringLiteral("print_area_clear"), i18nc("@action", "Clear Print Area"), QString(), {}, [this] {
        setPageSetup([](PageSetup &p) {
            p.printArea = CellRange();
        });
    });
    auto sheetToggle =
        [this](const QString &name, const QString &text, const std::function<bool(Sheet *)> &get, const std::function<void(Sheet *, bool)> &set) {
            auto *a = new KToggleAction(text, this);
            m_actions->addAction(name, a);
            connect(a, &QAction::triggered, this, [this, set, text](bool on) {
                m_document->workbook()->modifySheet(
                    m_sheet,
                    [set, on](Sheet *s) {
                        set(s, on);
                    },
                    text);
            });
            m_sheetToggles.insert(a, get);
            return a;
        };
    sheetToggle(
        QStringLiteral("view_gridlines"),
        i18nc("@option:check", "Gridlines"),
        [](Sheet *s) {
            return s->showGridlines();
        },
        [](Sheet *s, bool on) {
            s->setShowGridlines(on);
        });
    sheetToggle(
        QStringLiteral("view_headings"),
        i18nc("@option:check", "Headings"),
        [](Sheet *s) {
            return s->showHeadings();
        },
        [](Sheet *s, bool on) {
            s->setShowHeadings(on);
        });
    sheetToggle(
        QStringLiteral("print_gridlines"),
        i18nc("@option:check", "Print Gridlines"),
        [](Sheet *s) {
            return s->pageSetup().printGridlines;
        },
        [](Sheet *s, bool on) {
            PageSetup p = s->pageSetup();
            p.printGridlines = on;
            s->setPageSetup(p);
        });
    sheetToggle(
        QStringLiteral("print_headings"),
        i18nc("@option:check", "Print Headings"),
        [](Sheet *s) {
            return s->pageSetup().printHeadings;
        },
        [](Sheet *s, bool on) {
            PageSetup p = s->pageSetup();
            p.printHeadings = on;
            s->setPageSetup(p);
        });

    // ---- Formulas ----
    {
        auto *showFormulas = new KToggleAction(themeIcon(QStringLiteral("code-function")), i18nc("@action", "Show Formulas"), this);
        m_actions->addAction(QStringLiteral("show_formulas"), showFormulas);
        m_actions->setDefaultShortcut(showFormulas, QKeySequence(Qt::CTRL | Qt::Key_QuoteLeft));
        connect(showFormulas, &QAction::toggled, this, [this](bool on) {
            m_model->setShowFormulas(on);
        });
    }
    addAction(QStringLiteral("calculate_now"), i18nc("@action", "Calculate Now"), QStringLiteral("view-refresh"), QKeySequence(Qt::Key_F9), [this] {
        m_document->workbook()->recalculate();
    });

    // ---- Review ----
#if HAVE_SONNET
    KStandardAction::spelling(this, &MainWindow::spellCheck, m_actions);
    m_actions->setDefaultShortcut(action(QStringLiteral("tools_spelling")), QKeySequence(Qt::Key_F7));
#endif
    addAction(QStringLiteral("check_accessibility"), i18nc("@action", "Check Accessibility"), QStringLiteral("preferences-desktop-accessibility"), {}, [this] {
        checkAccessibility(true);
    });

    // ---- View ----
    {
        auto *formulaBar = new KToggleAction(i18nc("@option:check", "Formula Bar"), this);
        m_actions->addAction(QStringLiteral("view_formula_bar"), formulaBar);
        formulaBar->setChecked(KolumnSettings::showFormulaBar());
        connect(formulaBar, &QAction::toggled, this, [this](bool on) {
            m_formulaBar->setVisible(on);
            KolumnSettings::setShowFormulaBar(on);
            KolumnSettings::self()->save();
        });
        auto *ribbon = new KToggleAction(themeIcon(QStringLiteral("go-up")), i18nc("@action", "Collapse the Ribbon"), this);
        m_actions->addAction(QStringLiteral("view_collapse_ribbon"), ribbon);
        m_actions->setDefaultShortcut(ribbon, QKeySequence(Qt::CTRL | Qt::Key_F1));
        connect(ribbon, &QAction::toggled, this, [this](bool on) {
            m_ribbon->setCollapsed(on);
        });
    }
    KStandardAction::zoomIn(
        this,
        [this] {
            m_view->setZoom(m_view->zoom() + 10);
        },
        m_actions);
    KStandardAction::zoomOut(
        this,
        [this] {
            m_view->setZoom(m_view->zoom() - 10);
        },
        m_actions);
    KStandardAction::actualSize(
        this,
        [this] {
            m_view->setZoom(100);
        },
        m_actions)
        ->setText(i18nc("@action", "100%"));
    addAction(QStringLiteral("zoom_dialog"), i18nc("@action", "&Zoom…"), QStringLiteral("zoom-select"), {}, [this] {
        zoomDialog();
    });
    addAction(QStringLiteral("zoom_selection"), i18nc("@action", "Zoom to Selection"), QStringLiteral("zoom-fit-selection"), {}, [this] {
        const CellRange r = m_view->activeRange();
        int width = 0;
        int height = 0;
        for (int c = r.left; c <= r.right && c < r.left + 200; ++c) {
            width += m_view->columnWidth(c);
        }
        for (int row = r.top; row <= r.bottom && row < r.top + 500; ++row) {
            height += m_view->rowHeight(row);
        }
        if (width > 0 && height > 0) {
            const double factor = std::min(double(m_view->viewport()->width()) / width, double(m_view->viewport()->height()) / height);
            m_view->setZoom(int(m_view->zoom() * factor));
            m_view->scrollTo(m_model->index(r.top, r.left), QAbstractItemView::PositionAtTop);
        }
    });
    addAction(
        QStringLiteral("freeze_panes"),
        i18nc("@action", "Freeze Panes"),
        QStringLiteral("view-split-left-right"),
        {},
        [this] {
            // Freeze the rows above and the columns left of the active cell, or unfreeze.
            if (m_sheet->frozenRows() > 0 || m_sheet->frozenColumns() > 0) {
                freezePanes(0, 0);
            } else {
                const CellPosition pos = activeCell();
                freezePanes(pos.row, pos.column);
            }
        },
        i18nc("@info:tooltip", "Keep rows and columns visible while the rest of the sheet scrolls, based on the current selection."));
    addAction(
        QStringLiteral("freeze_top_row"),
        i18nc("@action", "Freeze Top Row"),
        QStringLiteral("view-split-top-bottom"),
        {},
        [this] {
            freezePanes(1, 0);
        },
        i18nc("@info:tooltip", "Keep the top row visible while scrolling through the rest of the sheet."));
    addAction(
        QStringLiteral("freeze_first_column"),
        i18nc("@action", "Freeze First Column"),
        QStringLiteral("view-split-left-right"),
        {},
        [this] {
            freezePanes(0, 1);
        },
        i18nc("@info:tooltip", "Keep the first column visible while scrolling through the rest of the sheet."));
    addAction(QStringLiteral("window_new"), i18nc("@action", "&New Window"), QStringLiteral("window-new"), {}, [] {
        auto *window = new MainWindow;
        window->newDocument();
        window->show();
    });
    KStandardAction::fullScreen(
        this,
        [this](bool on) {
            KToggleFullScreenAction::setFullScreen(this, on);
        },
        this,
        m_actions);

    // Search (Alt+Q), like "Tell me what you want to do"
    addAction(QStringLiteral("command_search"), i18nc("@action", "Search Commands…"), QStringLiteral("search"), QKeySequence(Qt::ALT | Qt::Key_Q), [this] {
        openCommandBar();
    });

    // ---- Help ----
    auto *help = new KHelpMenu(this);
    const QList<QPair<QString, KHelpMenu::MenuId>> helpActions = {
        {QStringLiteral("help_contents"), KHelpMenu::menuHelpContents},
        {QStringLiteral("help_report_bug"), KHelpMenu::menuReportBug},
        {QStringLiteral("help_about_app"), KHelpMenu::menuAboutApp},
        {QStringLiteral("help_about_kde"), KHelpMenu::menuAboutKDE},
        {QStringLiteral("help_whats_this"), KHelpMenu::menuWhatsThis},
        {QStringLiteral("help_donate"), KHelpMenu::menuDonate},
    };
    for (const auto &h : helpActions) {
        // KHelpMenu omits actions it cannot offer (e.g. no bug address).
        if (QAction *a = help->action(h.second)) {
            m_actions->addAction(h.first, a);
        }
    }

    // Apply user-configured shortcuts.
    m_actions->readSettings();
    m_actions->addAssociatedWidget(this);
}

QMenu *MainWindow::functionMenu(int category)
{
    auto *menu = new QMenu(this);
    for (const Formula::FunctionInfo &f : Formula::functions()) {
        if (int(f.category) != category) {
            continue;
        }
        const QString name = QString::fromLatin1(f.name);
        QAction *a = menu->addAction(name);
        a->setToolTip(QString::fromUtf8(f.syntax) + u'\n' + f.description.toString());
        connect(a, &QAction::triggered, this, [this, name] {
            insertFunction(name);
        });
    }
    menu->setToolTipsVisible(true);
    menu->addSeparator();
    menu->addAction(action(QStringLiteral("insert_function")));
    return menu;
}

void MainWindow::setupRibbon()
{
    auto large = [](RibbonGroup *g, QAction *a, QMenu *menu = nullptr, bool split = false) -> QToolButton * {
        return a ? g->addLargeButton(a, menu, split) : nullptr;
    };
    auto small = [](QAction *a, bool text = false, QMenu *menu = nullptr, bool split = false) {
        return RibbonGroup::smallButton(a, text, menu, split);
    };
    auto menuOf = [this](const QStringList &names) {
        auto *menu = new QMenu(this);
        for (const QString &n : names) {
            if (n.isEmpty()) {
                menu->addSeparator();
            } else if (QAction *a = action(n)) {
                menu->addAction(a);
            }
        }
        return menu;
    };

    // ===== Home =====
    {
        RibbonPage *page = m_ribbon->addPage(i18nc("@title:tab ribbon", "&Home"));

        RibbonGroup *clipboard = page->addGroup(i18nc("@title:group ribbon", "Clipboard"));
        QMenu *pasteMenu = menuOf({QStringLiteral("edit_paste"),
                                   QStringLiteral("edit_paste_formulas"),
                                   QStringLiteral("edit_paste_values"),
                                   QStringLiteral("edit_paste_formatting"),
                                   QStringLiteral("edit_paste_transpose"),
                                   QString(),
                                   QStringLiteral("edit_paste_special")});
        large(clipboard, action(QStringLiteral("edit_paste")), pasteMenu, true);
        const QList<QToolButton *> clip =
            clipboard->addSmallColumn({action(QStringLiteral("edit_cut")), action(QStringLiteral("edit_copy")), action(QStringLiteral("format_painter"))});
        if (clip.size() == 3) {
            clip[2]->installEventFilter(this); // double-click: sticky Format Painter
            clip[2]->setObjectName(QStringLiteral("formatPainterButton"));
        }
        clipboard->setDialogLauncher(action(QStringLiteral("edit_paste_special")));

        RibbonGroup *font = page->addGroup(i18nc("@title:group ribbon", "Font"));
        QWidget *fontCombo = m_fontAction->requestWidget(font);
        fontCombo->setMinimumWidth(120);
        fontCombo->setMaximumWidth(150);
        fontCombo->setAccessibleName(i18nc("@info:whatsthis accessible name", "Font"));
        QWidget *sizeCombo = m_fontSizeAction->requestWidget(font);
        sizeCombo->setAccessibleName(i18nc("@info:whatsthis accessible name", "Font Size"));
        sizeCombo->setMaximumWidth(sizeCombo->fontMetrics().horizontalAdvance(QStringLiteral("0000")) + 40);
        font->addRow(0, 0, {fontCombo, sizeCombo, small(action(QStringLiteral("format_font_grow"))), small(action(QStringLiteral("format_font_shrink")))});
        m_fillButton = new ColorButton(themeIcon(QStringLiteral("format-fill-color")),
                                       i18nc("@action", "Fill Color"),
                                       i18nc("@action:button", "No Fill"),
                                       QColor(0xFF, 0xFF, 0x00),
                                       font);
        m_fontColorButton = new ColorButton(themeIcon(QStringLiteral("format-text-color")),
                                            i18nc("@action", "Font Color"),
                                            i18nc("@action:button", "Automatic"),
                                            QColor(0xC0, 0x00, 0x00),
                                            font);
        connect(m_fillButton, &ColorButton::colorSelected, this, [this](const QColor &c) {
            applyFormat(
                [c](CellFormat &f) {
                    f.fillColor = c;
                },
                i18nc("@action undo text", "Fill Color"));
        });
        connect(m_fontColorButton, &ColorButton::colorSelected, this, [this](const QColor &c) {
            applyFormat(
                [c](CellFormat &f) {
                    f.textColor = c;
                },
                i18nc("@action undo text", "Font Color"));
        });
        QMenu *underlineMenu = menuOf({QStringLiteral("format_underline"), QStringLiteral("format_underline_double")});
        QMenu *bordersMenu = menuOf({QStringLiteral("format_border_bottom"),
                                     QStringLiteral("format_border_top"),
                                     QStringLiteral("format_border_left"),
                                     QStringLiteral("format_border_right"),
                                     QString(),
                                     QStringLiteral("format_border_none"),
                                     QStringLiteral("format_border_all"),
                                     QStringLiteral("format_border_outside"),
                                     QStringLiteral("format_border_thick_outside"),
                                     QStringLiteral("format_border_inside"),
                                     QString(),
                                     QStringLiteral("format_border_bottom_double"),
                                     QStringLiteral("format_border_thick_bottom"),
                                     QStringLiteral("format_border_top_bottom"),
                                     QString(),
                                     QStringLiteral("format_cells")});
        font->addRow(1,
                     0,
                     {small(action(QStringLiteral("format_bold"))),
                      small(action(QStringLiteral("format_italic"))),
                      small(action(QStringLiteral("format_underline")), false, underlineMenu, true),
                      nullptr,
                      small(action(QStringLiteral("format_border_bottom")), false, bordersMenu, true),
                      nullptr,
                      m_fillButton,
                      m_fontColorButton});
        auto *fontLauncher = new QAction(i18nc("@action", "Format Cells: Font"), this);
        connect(fontLauncher, &QAction::triggered, this, [this] {
            openFormatCells(2);
        });
        font->setDialogLauncher(fontLauncher);

        RibbonGroup *alignment = page->addGroup(i18nc("@title:group ribbon", "Alignment"));
        QMenu *orientationMenu = menuOf({QStringLiteral("format_rotate_ccw"),
                                         QStringLiteral("format_rotate_cw"),
                                         QStringLiteral("format_vertical_text"),
                                         QStringLiteral("format_rotate_up"),
                                         QStringLiteral("format_rotate_down")});
        auto *orientationAction = new QAction(themeIcon(QStringLiteral("format-text-direction-vertical"), QStringLiteral("object-rotate-left")),
                                              i18nc("@action", "Orientation"),
                                              this);
        m_actions->addAction(QStringLiteral("format_orientation"), orientationAction);
        connect(orientationAction, &QAction::triggered, this, [this] {
            action(QStringLiteral("format_rotate_ccw"))->trigger();
        });
        alignment->addRow(0,
                          0,
                          {small(action(QStringLiteral("format_align_top"))),
                           small(action(QStringLiteral("format_align_middle"))),
                           small(action(QStringLiteral("format_align_bottom"))),
                           nullptr,
                           small(orientationAction, false, orientationMenu, false),
                           nullptr,
                           small(action(QStringLiteral("format_wrap")), true)});
        QMenu *mergeMenu = menuOf(
            {QStringLiteral("format_merge_center"), QStringLiteral("format_merge_across"), QStringLiteral("format_merge"), QStringLiteral("format_unmerge")});
        alignment->addRow(1,
                          0,
                          {small(action(QStringLiteral("format_align_left"))),
                           small(action(QStringLiteral("format_align_center"))),
                           small(action(QStringLiteral("format_align_right"))),
                           nullptr,
                           small(action(QStringLiteral("format_indent_less"))),
                           small(action(QStringLiteral("format_indent_more"))),
                           nullptr,
                           small(action(QStringLiteral("format_merge_center")), true, mergeMenu, true)});
        auto *alignLauncher = new QAction(i18nc("@action", "Format Cells: Alignment"), this);
        connect(alignLauncher, &QAction::triggered, this, [this] {
            openFormatCells(1);
        });
        alignment->setDialogLauncher(alignLauncher);

        RibbonGroup *number = page->addGroup(i18nc("@title:group ribbon", "Number"));
        m_numberFormatBox = new QComboBox(number);
        m_numberFormatBox->setAccessibleName(i18nc("@info:whatsthis accessible name", "Number Format"));
        m_numberFormatBox->addItems({i18nc("@item number format", "General"),
                                     i18nc("@item number format", "Number"),
                                     i18nc("@item number format", "Currency"),
                                     i18nc("@item number format", "Accounting"),
                                     i18nc("@item number format", "Short Date"),
                                     i18nc("@item number format", "Long Date"),
                                     i18nc("@item number format", "Time"),
                                     i18nc("@item number format", "Percentage"),
                                     i18nc("@item number format", "Fraction"),
                                     i18nc("@item number format", "Scientific"),
                                     i18nc("@item number format", "Text"),
                                     i18nc("@item number format", "More Number Formats…")});
        m_numberFormatBox->setMinimumWidth(110);
        connect(m_numberFormatBox, &QComboBox::activated, this, [this](int index) {
            const QLocale loc;
            const QStringList codes = {QStringLiteral("General"),
                                       NumberFormat::numberCode(2, false),
                                       NumberFormat::currencyCode(loc),
                                       NumberFormat::accountingCode(loc),
                                       NumberFormat::shortDateCode(loc),
                                       NumberFormat::longDateCode(loc),
                                       NumberFormat::timeCode(loc),
                                       NumberFormat::percentCode(2),
                                       NumberFormat::fractionCode(),
                                       NumberFormat::scientificCode(2),
                                       NumberFormat::textCode()};
            if (index < codes.size()) {
                setNumberFormat(codes[index], m_numberFormatBox->itemText(index));
            } else {
                openFormatCells(0);
            }
            m_view->setFocus();
        });
        number->addRow(0, 0, {m_numberFormatBox});
        QMenu *accountingMenu = menuOf({QStringLiteral("format_number_accounting"), QStringLiteral("format_number_currency")});
        number->addRow(1,
                       0,
                       {small(action(QStringLiteral("format_number_accounting")), false, accountingMenu, true),
                        small(action(QStringLiteral("format_number_percent"))),
                        small(action(QStringLiteral("format_number_comma"))),
                        nullptr,
                        small(action(QStringLiteral("format_decimal_more"))),
                        small(action(QStringLiteral("format_decimal_less")))});
        auto *numberLauncher = new QAction(i18nc("@action", "Format Cells: Number"), this);
        connect(numberLauncher, &QAction::triggered, this, [this] {
            openFormatCells(0);
        });
        number->setDialogLauncher(numberLauncher);

        RibbonGroup *stylesGroup = page->addGroup(i18nc("@title:group ribbon", "Styles"));
        auto *cellStyles = new QAction(themeIcon(QStringLiteral("format-stroke-color"), QStringLiteral("draw-brush")), i18nc("@action", "Cell Styles"), this);
        m_actions->addAction(QStringLiteral("cell_styles"), cellStyles);
        QMenu *stylesMenu = new QMenu(this);
        stylesMenu->addSection(i18nc("@title:menu", "Good, Bad and Neutral"));
        for (const QString &s : {QStringLiteral("normal"), QStringLiteral("good"), QStringLiteral("bad"), QStringLiteral("neutral")}) {
            stylesMenu->addAction(action(QStringLiteral("cell_style_") + s));
        }
        stylesMenu->addSection(i18nc("@title:menu", "Data and Model"));
        for (const QString &s : {QStringLiteral("calculation"), QStringLiteral("input"), QStringLiteral("output"), QStringLiteral("note")}) {
            stylesMenu->addAction(action(QStringLiteral("cell_style_") + s));
        }
        stylesMenu->addSection(i18nc("@title:menu", "Titles and Headings"));
        for (const QString &s : {QStringLiteral("title"),
                                 QStringLiteral("heading1"),
                                 QStringLiteral("heading2"),
                                 QStringLiteral("heading3"),
                                 QStringLiteral("heading4"),
                                 QStringLiteral("total")}) {
            stylesMenu->addAction(action(QStringLiteral("cell_style_") + s));
        }
        stylesGroup->addWidget(small(cellStyles, true, stylesMenu), 0, 0);

        RibbonGroup *cells = page->addGroup(i18nc("@title:group ribbon", "Cells"));
        auto *insertAction = new QAction(themeIcon(QStringLiteral("insertcell"), QStringLiteral("insert-table")), i18nc("@action ribbon", "Insert"), this);
        m_actions->addAction(QStringLiteral("cells_insert"), insertAction);
        connect(insertAction, &QAction::triggered, this, [this] {
            insertOrDeleteCellsDialog(true);
        });
        // Stacked like Microsoft Excel at medium window widths.
        cells->addWidget(small(insertAction,
                               true,
                               menuOf({QStringLiteral("insert_cells"),
                                       QString(),
                                       QStringLiteral("insert_rows"),
                                       QStringLiteral("insert_columns"),
                                       QString(),
                                       QStringLiteral("insert_sheet")}),
                               true),
                         0,
                         0);
        auto *deleteAction =
            new QAction(themeIcon(QStringLiteral("removecell"), QStringLiteral("edit-table-delete-row")), i18nc("@action ribbon", "Delete"), this);
        m_actions->addAction(QStringLiteral("cells_delete"), deleteAction);
        connect(deleteAction, &QAction::triggered, this, [this] {
            insertOrDeleteCellsDialog(false);
        });
        cells->addWidget(small(deleteAction,
                               true,
                               menuOf({QStringLiteral("delete_cells"),
                                       QString(),
                                       QStringLiteral("delete_rows"),
                                       QStringLiteral("delete_columns"),
                                       QString(),
                                       QStringLiteral("delete_sheet")}),
                               true),
                         1,
                         0);
        auto *formatAction =
            new QAction(themeIcon(QStringLiteral("tool_cellformatting"), QStringLiteral("format-text-color")), i18nc("@action ribbon", "Format"), this);
        m_actions->addAction(QStringLiteral("cells_format"), formatAction);
        QMenu *formatMenu = new QMenu(this);
        formatMenu->addSection(i18nc("@title:menu", "Cell Size"));
        for (const QString &n :
             {QStringLiteral("row_height"), QStringLiteral("autofit_rows"), QStringLiteral("column_width"), QStringLiteral("autofit_columns")}) {
            formatMenu->addAction(action(n));
        }
        formatMenu->addSection(i18nc("@title:menu", "Visibility"));
        QMenu *hideMenu = formatMenu->addMenu(i18nc("@title:menu", "Hide && Unhide"));
        for (const QString &n : {QStringLiteral("hide_rows"),
                                 QStringLiteral("hide_columns"),
                                 QStringLiteral("hide_sheet"),
                                 QString(),
                                 QStringLiteral("unhide_rows"),
                                 QStringLiteral("unhide_columns"),
                                 QStringLiteral("unhide_sheet")}) {
            if (n.isEmpty()) {
                hideMenu->addSeparator();
            } else {
                hideMenu->addAction(action(n));
            }
        }
        formatMenu->addSection(i18nc("@title:menu", "Organize Sheets"));
        formatMenu->addAction(action(QStringLiteral("rename_sheet")));
        formatMenu->addAction(action(QStringLiteral("sheet_tab_color")));
        formatMenu->addSection(i18nc("@title:menu", "Protection"));
        formatMenu->addAction(action(QStringLiteral("format_cells")));
        cells->addWidget(small(formatAction, true, formatMenu), 2, 0);

        RibbonGroup *editing = page->addGroup(i18nc("@title:group ribbon", "Editing"));
        QMenu *sumMenu = menuOf({QStringLiteral("autosum"),
                                 QStringLiteral("autosum_average"),
                                 QStringLiteral("autosum_count"),
                                 QStringLiteral("autosum_max"),
                                 QStringLiteral("autosum_min"),
                                 QString(),
                                 QStringLiteral("insert_function")});
        auto *fillAction = new QAction(themeIcon(QStringLiteral("go-down")), i18nc("@action ribbon", "Fill"), this);
        m_actions->addAction(QStringLiteral("editing_fill"), fillAction);
        auto *clearAction = new QAction(themeIcon(QStringLiteral("edit-clear")), i18nc("@action ribbon", "Clear"), this);
        m_actions->addAction(QStringLiteral("editing_clear"), clearAction);
        auto *sortAction = new QAction(themeIcon(QStringLiteral("view-sort")), i18nc("@action ribbon", "Sort && Filter"), this);
        m_actions->addAction(QStringLiteral("editing_sort"), sortAction);
        auto *findAction = new QAction(themeIcon(QStringLiteral("edit-find")), i18nc("@action ribbon", "Find && Select"), this);
        m_actions->addAction(QStringLiteral("editing_find"), findAction);
        editing->addWidget(small(action(QStringLiteral("autosum")), true, sumMenu, true), 0, 0);
        editing->addWidget(
            small(fillAction,
                  true,
                  menuOf(
                      {QStringLiteral("edit_fill_down"), QStringLiteral("edit_fill_right"), QStringLiteral("edit_fill_up"), QStringLiteral("edit_fill_left")})),
            1,
            0);
        editing->addWidget(
            small(clearAction, true, menuOf({QStringLiteral("edit_clear_all"), QStringLiteral("edit_clear_formats"), QStringLiteral("edit_clear_contents")})),
            2,
            0);
        editing->addWidget(small(sortAction,
                                 true,
                                 menuOf({QStringLiteral("sort_ascending"),
                                         QStringLiteral("sort_descending"),
                                         QStringLiteral("sort_custom"),
                                         QString(),
                                         QStringLiteral("filter"),
                                         QStringLiteral("filter_clear"),
                                         QStringLiteral("filter_reapply")})),
                           0,
                           1);
        editing->addWidget(small(findAction, true, menuOf({QStringLiteral("edit_find"), QStringLiteral("edit_replace"), QStringLiteral("edit_goto")})), 1, 1);
    }

    // ===== Insert =====
    {
        RibbonPage *page = m_ribbon->addPage(i18nc("@title:tab ribbon", "I&nsert"));
        RibbonGroup *cells = page->addGroup(i18nc("@title:group ribbon", "Cells"));
        cells->addSmallColumn({action(QStringLiteral("insert_rows")), action(QStringLiteral("insert_columns")), action(QStringLiteral("insert_sheet"))});
        RibbonGroup *functions = page->addGroup(i18nc("@title:group ribbon", "Functions"));
        large(functions, action(QStringLiteral("insert_function")));
        RibbonGroup *symbols = page->addGroup(i18nc("@title:group ribbon", "Symbols"));
        large(symbols, action(QStringLiteral("insert_symbol")));
        symbols->addSmallColumn({action(QStringLiteral("insert_date")), action(QStringLiteral("insert_time"))});
    }

    // ===== Page Layout =====
    {
        RibbonPage *page = m_ribbon->addPage(i18nc("@title:tab ribbon", "&Page Layout"));
        RibbonGroup *setup = page->addGroup(i18nc("@title:group ribbon", "Page Setup"));
        auto pageButton = [this, &large, &menuOf, setup](const QString &name, const QString &text, const QString &icon, const QStringList &items) {
            auto *a = new QAction(themeIcon(icon, QStringLiteral("document-properties")), text, this);
            m_actions->addAction(name, a);
            large(setup, a, menuOf(items));
        };
        pageButton(QStringLiteral("page_margins"),
                   i18nc("@action ribbon", "Margins"),
                   QStringLiteral("distribute-horizontal-page-symbolic"),
                   {QStringLiteral("margins_normal"), QStringLiteral("margins_wide"), QStringLiteral("margins_narrow")});
        pageButton(QStringLiteral("page_orientation"),
                   i18nc("@action ribbon", "Orientation"),
                   QStringLiteral("page-simple"),
                   {QStringLiteral("orientation_portrait"), QStringLiteral("orientation_landscape")});
        pageButton(QStringLiteral("page_size"),
                   i18nc("@action ribbon", "Size"),
                   QStringLiteral("page-zoom"),
                   {QStringLiteral("paper_a4"),
                    QStringLiteral("paper_letter"),
                    QStringLiteral("paper_legal"),
                    QStringLiteral("paper_a3"),
                    QStringLiteral("paper_a5")});
        pageButton(QStringLiteral("page_print_area"),
                   i18nc("@action ribbon", "Print Area"),
                   QStringLiteral("document-print-preview"),
                   {QStringLiteral("print_area_set"), QStringLiteral("print_area_clear")});
        setup->setDialogLauncher(action(QStringLiteral("file_print")));

        RibbonGroup *options = page->addGroup(i18nc("@title:group ribbon", "Sheet Options"));
        options->addSmallColumn({action(QStringLiteral("view_gridlines")), action(QStringLiteral("print_gridlines"))});
        options->addSmallColumn({action(QStringLiteral("view_headings")), action(QStringLiteral("print_headings"))});
    }

    // ===== Formulas =====
    {
        RibbonPage *page = m_ribbon->addPage(i18nc("@title:tab ribbon", "For&mulas"));
        RibbonGroup *library = page->addGroup(i18nc("@title:group ribbon", "Function Library"));
        large(library, action(QStringLiteral("insert_function")));
        QMenu *sumMenu = menuOf({QStringLiteral("autosum"),
                                 QStringLiteral("autosum_average"),
                                 QStringLiteral("autosum_count"),
                                 QStringLiteral("autosum_max"),
                                 QStringLiteral("autosum_min")});
        large(library, action(QStringLiteral("autosum")), sumMenu, true);
        using C = Formula::FunctionInfo::Category;
        const QList<QPair<C, QString>> categories = {{C::Financial, QStringLiteral("view-financial-account-savings")},
                                                     {C::Logical, QStringLiteral("code-context")},
                                                     {C::Text, QStringLiteral("draw-text")},
                                                     {C::DateTime, QStringLiteral("view-calendar-day")},
                                                     {C::LookupReference, QStringLiteral("edit-find")},
                                                     {C::MathTrig, QStringLiteral("accessories-calculator")}};
        for (const auto &c : categories) {
            // "&" would become a mnemonic in button labels ("Date & Time").
            auto *a = new QAction(themeIcon(c.second, QStringLiteral("code-function")),
                                  InsertFunctionDialog::categoryName(int(c.first)).replace(u'&', QStringLiteral("&&")),
                                  this);
            m_actions->addAction(QStringLiteral("function_category_%1").arg(int(c.first)), a);
            large(library, a, functionMenu(int(c.first)));
        }
        auto *more = new QAction(themeIcon(QStringLiteral("code-function")), i18nc("@action ribbon", "More Functions"), this);
        m_actions->addAction(QStringLiteral("function_category_more"), more);
        auto *moreMenu = new QMenu(this);
        moreMenu->addMenu(functionMenu(int(C::Statistical)))->setText(InsertFunctionDialog::categoryName(int(C::Statistical)));
        moreMenu->addMenu(functionMenu(int(C::Information)))->setText(InsertFunctionDialog::categoryName(int(C::Information)));
        large(library, more, moreMenu);

        RibbonGroup *auditing = page->addGroup(i18nc("@title:group ribbon", "Formula Auditing"));
        auditing->addSmallColumn({action(QStringLiteral("show_formulas"))});
        RibbonGroup *calculation = page->addGroup(i18nc("@title:group ribbon", "Calculation"));
        calculation->addSmallColumn({action(QStringLiteral("calculate_now"))});
    }

    // ===== Data =====
    {
        RibbonPage *page = m_ribbon->addPage(i18nc("@title:tab ribbon", "D&ata"));
        RibbonGroup *sort = page->addGroup(i18nc("@title:group ribbon", "Sort && Filter"));
        sort->addSmallColumn({action(QStringLiteral("sort_ascending")), action(QStringLiteral("sort_descending"))});
        large(sort, action(QStringLiteral("sort_custom")));
        large(sort, action(QStringLiteral("filter")));
        sort->addSmallColumn({action(QStringLiteral("filter_clear")), action(QStringLiteral("filter_reapply"))});
        RibbonGroup *tools = page->addGroup(i18nc("@title:group ribbon", "Data Tools"));
        large(tools, action(QStringLiteral("remove_duplicates")));
    }

    // ===== Review =====
    {
        RibbonPage *page = m_ribbon->addPage(i18nc("@title:tab ribbon", "&Review"));
#if HAVE_SONNET
        RibbonGroup *proofing = page->addGroup(i18nc("@title:group ribbon", "Proofing"));
        large(proofing, action(QStringLiteral("tools_spelling")));
#endif
        RibbonGroup *accessibility = page->addGroup(i18nc("@title:group ribbon", "Accessibility"));
        large(accessibility, action(QStringLiteral("check_accessibility")));
    }

    // ===== View =====
    {
        RibbonPage *page = m_ribbon->addPage(i18nc("@title:tab ribbon", "Vie&w"));
        RibbonGroup *show = page->addGroup(i18nc("@title:group ribbon", "Show"));
        show->addSmallColumn({action(QStringLiteral("view_gridlines")), action(QStringLiteral("view_formula_bar")), action(QStringLiteral("view_headings"))});
        RibbonGroup *zoom = page->addGroup(i18nc("@title:group ribbon", "Zoom"));
        large(zoom, action(QStringLiteral("zoom_dialog")));
        large(zoom, action(QStringLiteral("view_actual_size")));
        large(zoom, action(QStringLiteral("zoom_selection")));
        RibbonGroup *window = page->addGroup(i18nc("@title:group ribbon", "Window"));
        large(window, action(QStringLiteral("window_new")));
        large(window,
              action(QStringLiteral("freeze_panes")),
              menuOf({QStringLiteral("freeze_panes"), QStringLiteral("freeze_top_row"), QStringLiteral("freeze_first_column")}),
              true);
        large(window, action(QStringLiteral("fullscreen")));
    }

    // ===== Help =====
    {
        RibbonPage *page = m_ribbon->addPage(i18nc("@title:tab ribbon", "He&lp"));
        RibbonGroup *help = page->addGroup(i18nc("@title:group ribbon", "Help"));
        large(help, action(QStringLiteral("help_contents")));
        large(help, action(QStringLiteral("help_report_bug")));
        large(help, action(QStringLiteral("options_configure_keybinding")));
        RibbonGroup *about = page->addGroup(i18nc("@title:group ribbon", "About"));
        about->addSmallColumn({action(QStringLiteral("help_about_app")), action(QStringLiteral("help_about_kde"))});
    }

    // Any action triggered from a temporarily shown (collapsed) ribbon closes it.
    for (QAction *a : m_actions->actions()) {
        connect(a, &QAction::triggered, m_ribbon, &Ribbon::dismissTemporaryPage);
    }
}

void MainWindow::openCommandBar()
{
    // KCommandBar is KDE's command palette (as in Kate, Okular, Dolphin):
    // the equivalent of Office's "Search" box.
    auto *bar = new KCommandBar(this);
    QList<KCommandBar::ActionGroup> groups;
    KCommandBar::ActionGroup all;
    all.name = i18nc("@title:group command bar", "Commands");
    for (QAction *a : m_actions->actions()) {
        if (!a->text().isEmpty() && a->isVisible()) {
            all.actions.append(a);
        }
    }
    groups.append(all);
    bar->setActions(groups);
    bar->show();
}
