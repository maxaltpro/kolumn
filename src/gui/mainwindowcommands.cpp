/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

// Editing commands of MainWindow.

#include "mainwindow.h"

#include "accessibilitychecker.h"
#include "config-kolumn.h"
#include "core/formula/evaluator.h"
#include "core/formula/tokenizer.h"
#include "core/inputparser.h"
#include "core/numberformat.h"
#include "core/search.h"
#include "core/workbook.h"
#include "dialogs/customfilterdialog.h"
#include "dialogs/findreplacedialog.h"
#include "dialogs/formatcellsdialog.h"
#include "dialogs/insertfunctiondialog.h"
#include "dialogs/pastespecialdialog.h"
#include "dialogs/sortdialog.h"
#include "document.h"
#include "filterpopup.h"
#include "formulabar.h"
#include "sheetmodel.h"
#include "sheettabbar.h"
#include "sheetview.h"
#include "statusbar.h"

#include <KActionCollection>
#include <KCharSelect>
#include <KLocalizedString>
#include <KMessageBox>

#if HAVE_SONNET
#include <Sonnet/BackgroundChecker>
#include <Sonnet/Dialog>
#endif

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QColorDialog>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QFormLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QListWidget>
#include <QMenu>
#include <QMimeData>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QStyleOptionViewItem>
#include <QVBoxLayout>

#include <cmath>

QList<CellRange> MainWindow::selection() const
{
    return m_view->selectedRanges();
}

CellPosition MainWindow::activeCell() const
{
    return m_view->currentCell();
}

const CellFormat &MainWindow::activeFormat() const
{
    const CellPosition pos = activeCell();
    return m_document->workbook()->cellFormat(m_sheet, pos.row, pos.column);
}

void MainWindow::applyFormat(const std::function<void(CellFormat &)> &modifier, const QString &undoText)
{
    m_view->commitEditing();
    m_document->workbook()->modifyFormat(m_sheet, selection(), modifier, undoText);
    updateActionsForCell();
    m_view->applyLayout();
}

void MainWindow::setNumberFormat(const QString &code, const QString &undoText)
{
    applyFormat(
        [code](CellFormat &f) {
            f.numberFormat = code;
        },
        undoText);
    updateFormulaBar();
}

void MainWindow::applyBorders(const QString &mode, const CellBorder &line)
{
    m_view->commitEditing();
    Workbook *wb = m_document->workbook();
    QList<Workbook::CellChange> changes;
    for (CellRange range : selection()) {
        if (qint64(range.rowCount()) * range.columnCount() > 200000) {
            range = range.intersected(m_sheet->usedRange());
            if (!range.isValid()) {
                continue;
            }
        }
        for (int r = range.top; r <= range.bottom; ++r) {
            for (int c = range.left; c <= range.right; ++c) {
                const Cell *old = m_sheet->cell(r, c);
                Cell cell = old ? *old : Cell();
                CellFormat f = wb->format(cell.styleId);
                const bool top = r == range.top;
                const bool bottom = r == range.bottom;
                const bool left = c == range.left;
                const bool right = c == range.right;
                CellBorder thick{CellBorder::Style::Thick, line.color};
                CellBorder dbl{CellBorder::Style::Double, line.color};
                if (mode == u"bottom" && bottom) {
                    f.bottomBorder = line;
                } else if (mode == u"top" && top) {
                    f.topBorder = line;
                } else if (mode == u"left" && left) {
                    f.leftBorder = line;
                } else if (mode == u"right" && right) {
                    f.rightBorder = line;
                } else if (mode == u"none") {
                    f.leftBorder = f.rightBorder = f.topBorder = f.bottomBorder = CellBorder();
                } else if (mode == u"all") {
                    f.leftBorder = f.rightBorder = f.topBorder = f.bottomBorder = line;
                } else if (mode == u"outside" || mode == u"thick_outside") {
                    const CellBorder b = mode == u"outside" ? line : thick;
                    if (top) {
                        f.topBorder = b;
                    }
                    if (bottom) {
                        f.bottomBorder = b;
                    }
                    if (left) {
                        f.leftBorder = b;
                    }
                    if (right) {
                        f.rightBorder = b;
                    }
                } else if (mode == u"inside") {
                    if (!top) {
                        f.topBorder = line;
                    }
                    if (!bottom) {
                        f.bottomBorder = line;
                    }
                    if (!left) {
                        f.leftBorder = line;
                    }
                    if (!right) {
                        f.rightBorder = line;
                    }
                } else if (mode == u"bottom_double" && bottom) {
                    f.bottomBorder = dbl;
                } else if (mode == u"thick_bottom" && bottom) {
                    f.bottomBorder = thick;
                } else if (mode == u"top_bottom") {
                    if (top) {
                        f.topBorder = line;
                    }
                    if (bottom) {
                        f.bottomBorder = line;
                    }
                } else {
                    continue;
                }
                cell.styleId = wb->internFormat(f);
                changes.append({r, c, cell});
            }
        }
    }
    wb->setCells(m_sheet, changes, i18nc("@action undo text", "Borders"));
}

void MainWindow::applyCellStyle(const QString &style)
{
    // Microsoft Excel's built-in cell styles (colours from the default Office theme).
    applyFormat(
        [style, this](CellFormat &f) {
            const QString numberFormat = f.numberFormat;
            f = CellFormat();
            f.numberFormat = numberFormat;
            const double base = m_model->defaultFont().pointSizeF();
            auto thin = [](QRgb c) {
                return CellBorder{CellBorder::Style::Thin, QColor::fromRgb(c)};
            };
            if (style == u"good") {
                f.fillColor = QColor(0xC6EFCE);
                f.textColor = QColor(0x006100);
            } else if (style == u"bad") {
                f.fillColor = QColor(0xFFC7CE);
                f.textColor = QColor(0x9C0006);
            } else if (style == u"neutral") {
                f.fillColor = QColor(0xFFEB9C);
                f.textColor = QColor(0x9C5700);
            } else if (style == u"title") {
                f.fontSize = base * 18.0 / 11.0;
                f.bold = true;
                f.textColor = QColor(0x44546A);
            } else if (style == u"heading1") {
                f.fontSize = base * 15.0 / 11.0;
                f.bold = true;
                f.textColor = QColor(0x44546A);
                f.bottomBorder = CellBorder{CellBorder::Style::Thick, QColor(0x4472C4)};
            } else if (style == u"heading2") {
                f.fontSize = base * 13.0 / 11.0;
                f.bold = true;
                f.textColor = QColor(0x44546A);
                f.bottomBorder = CellBorder{CellBorder::Style::Thick, QColor(0xA2B8E1)};
            } else if (style == u"heading3") {
                f.bold = true;
                f.textColor = QColor(0x44546A);
                f.bottomBorder = CellBorder{CellBorder::Style::Medium, QColor(0x8EA9DB)};
            } else if (style == u"heading4") {
                f.bold = true;
                f.textColor = QColor(0x44546A);
            } else if (style == u"total") {
                f.bold = true;
                f.topBorder = thin(0x4472C4);
                f.bottomBorder = CellBorder{CellBorder::Style::Double, QColor(0x4472C4)};
            } else if (style == u"input") {
                f.fillColor = QColor(0xFFCC99);
                f.textColor = QColor(0x3F3F76);
                f.leftBorder = f.rightBorder = f.topBorder = f.bottomBorder = thin(0x7F7F7F);
            } else if (style == u"output") {
                f.fillColor = QColor(0xF2F2F2);
                f.textColor = QColor(0x3F3F3F);
                f.bold = true;
                f.leftBorder = f.rightBorder = f.topBorder = f.bottomBorder = thin(0x3F3F3F);
            } else if (style == u"calculation") {
                f.fillColor = QColor(0xF2F2F2);
                f.textColor = QColor(0xFA7D00);
                f.bold = true;
                f.leftBorder = f.rightBorder = f.topBorder = f.bottomBorder = thin(0x7F7F7F);
            } else if (style == u"note") {
                f.fillColor = QColor(0xFFFFCC);
                f.leftBorder = f.rightBorder = f.topBorder = f.bottomBorder = thin(0xB2B2B2);
            }
        },
        i18nc("@action undo text", "Cell Style"));
}

// ---- Clipboard ----

void MainWindow::editCopy()
{
    m_view->commitEditing();
    const CellRange range = m_view->activeRange();
    QApplication::clipboard()->setMimeData(Clipboard::copy(m_document->workbook(), m_sheet, range));
    m_cutSheet = nullptr;
    m_cutRange = CellRange();
    m_view->setCopyRange(range);
    m_statusBar->showMessage(i18nc("@info:status", "Select destination and press Enter or choose Paste"), 0);
}

void MainWindow::editCut()
{
    editCopy();
    m_cutSheet = m_sheet;
    m_cutRange = m_view->activeRange();
}

void MainWindow::editPaste(Clipboard::PasteMode mode, bool transpose)
{
    m_view->commitEditing();
    const QMimeData *mime = QApplication::clipboard()->mimeData();
    if (!mime) {
        return;
    }
    const bool cut = m_cutSheet != nullptr && mime->hasFormat(QString::fromLatin1(Clipboard::MimeType));
    const CellRange pasted =
        Clipboard::paste(m_document->workbook(), m_sheet, activeCell(), mime, mode, transpose, cut ? m_cutSheet : nullptr, cut ? m_cutRange : CellRange());
    if (pasted.isValid()) {
        m_view->selectRange(pasted);
    }
    if (cut) {
        m_cutSheet = nullptr;
        m_cutRange = CellRange();
        m_view->setCopyRange(CellRange());
        QApplication::clipboard()->clear();
    }
    m_statusBar->clearMessage();
    m_view->applyLayout();
}

void MainWindow::editPasteSpecial()
{
    PasteSpecialDialog dialog(this);
    if (dialog.exec() == QDialog::Accepted) {
        editPaste(dialog.mode(), dialog.transpose());
    }
}

void MainWindow::formatPainter(bool sticky)
{
    m_painterFormat = activeFormat();
    m_painterSticky = sticky;
    m_view->viewport()->setCursor(QCursor(QIcon::fromTheme(QStringLiteral("draw-brush")).pixmap(22), 0, 21));
}

void MainWindow::clearSelection(int mode)
{
    m_view->commitEditing();
    const Workbook::ClearMode clear = mode == 0 ? Workbook::ClearMode::All : (mode == 1 ? Workbook::ClearMode::Contents : Workbook::ClearMode::Formats);
    m_document->workbook()->clearCells(m_sheet, selection(), clear);
    updateFormulaBar();
}

// ---- Fill ----

void MainWindow::fillDirection(int dRow, int dColumn)
{
    m_view->commitEditing();
    const CellRange range = m_view->activeRange();
    CellRange source = range;
    if (dRow > 0) {
        source.bottom = source.top;
    } else if (dRow < 0) {
        source.top = source.bottom;
    } else if (dColumn > 0) {
        source.right = source.left;
    } else {
        source.left = source.right;
    }
    if (range.isSingleCell()) {
        // Ctrl+D on a single cell copies from the cell above (Ctrl+R: from the left).
        source =
            CellRange(range.top - (dRow > 0 ? 1 : 0), range.left - (dColumn > 0 ? 1 : 0), range.top - (dRow > 0 ? 1 : 0), range.left - (dColumn > 0 ? 1 : 0));
        if (!source.isValid()) {
            return;
        }
        Workbook *wb = m_document->workbook();
        const Cell *from = m_sheet->cell(source.topLeft());
        Cell cell = from ? *from : Cell();
        if (cell.hasFormula()) {
            cell.formula = Formula::translate(cell.formula, range.top - source.top, range.left - source.left);
        }
        wb->setCells(m_sheet, {{range.top, range.left, cell}}, i18nc("@action undo text", "Fill"));
        return;
    }
    Workbook *wb = m_document->workbook();
    QList<Workbook::CellChange> changes;
    for (int r = range.top; r <= range.bottom; ++r) {
        for (int c = range.left; c <= range.right; ++c) {
            if (source.contains(r, c)) {
                continue;
            }
            const int sr = dRow != 0 ? source.top : r;
            const int sc = dColumn != 0 ? source.left : c;
            const Cell *from = m_sheet->cell(sr, sc);
            Cell cell = from ? *from : Cell();
            if (cell.hasFormula()) {
                cell.formula = Formula::translate(cell.formula, r - sr, c - sc);
            }
            changes.append({r, c, cell});
        }
    }
    wb->setCells(m_sheet, changes, i18nc("@action undo text", "Fill"));
}

namespace
{
/// Splits "Item 12" into ("Item ", 12, width 2).
bool splitTrailingNumber(const QString &text, QString &prefix, qint64 &number, int &width)
{
    static const QRegularExpression rx(QStringLiteral("^(.*?)(\\d+)$"));
    const QRegularExpressionMatch m = rx.match(text);
    if (!m.hasMatch() || m.captured(1).isEmpty()) {
        return false;
    }
    prefix = m.captured(1);
    number = m.captured(2).toLongLong();
    width = int(m.captured(2).size());
    return true;
}

/// Index of @p text in the locale's day or month names, and the list it belongs to.
int sequenceIndex(const QString &text, QStringList &list)
{
    const QLocale locale;
    const QList<std::function<QString(int)>> sources = {
        [&](int i) {
            return locale.dayName(i % 7 + 1, QLocale::LongFormat);
        },
        [&](int i) {
            return locale.dayName(i % 7 + 1, QLocale::ShortFormat);
        },
        [&](int i) {
            return locale.monthName(i % 12 + 1, QLocale::LongFormat);
        },
        [&](int i) {
            return locale.monthName(i % 12 + 1, QLocale::ShortFormat);
        },
    };
    const int counts[] = {7, 7, 12, 12};
    for (int s = 0; s < 4; ++s) {
        QStringList names;
        for (int i = 0; i < counts[s]; ++i) {
            names.append(sources[s](i));
        }
        for (int i = 0; i < names.size(); ++i) {
            if (names[i].compare(text, Qt::CaseInsensitive) == 0) {
                list = names;
                return i;
            }
        }
    }
    return -1;
}
}

void MainWindow::autoFill(const CellRange &source, const CellRange &target)
{
    Workbook *wb = m_document->workbook();
    const bool vertical = target.rowCount() != source.rowCount();
    const bool forward = vertical ? target.bottom > source.bottom : target.right > source.right;
    QList<Workbook::CellChange> changes;

    const int lines = vertical ? source.columnCount() : source.rowCount();
    const int length = vertical ? source.rowCount() : source.columnCount();
    for (int line = 0; line < lines; ++line) {
        auto sourceAt = [&](int i) -> CellPosition {
            return vertical ? CellPosition(source.top + i, source.left + line) : CellPosition(source.top + line, source.left + i);
        };
        QList<const Cell *> cells;
        bool allNumbers = true;
        for (int i = 0; i < length; ++i) {
            const Cell *cell = m_sheet->cell(sourceAt(i));
            cells.append(cell);
            allNumbers &= cell && !cell->hasFormula() && cell->value.isNumber();
        }
        double step = 0;
        bool series = false;
        if (allNumbers && length >= 2) {
            step = (cells.last()->value.asNumber() - cells.first()->value.asNumber()) / (length - 1);
            series = true;
        } else if (allNumbers && length == 1) {
            // A single date continues by one day; a single plain number is copied (as in Microsoft Excel).
            const QString code = wb->format(cells.first()->styleId).numberFormat;
            if (NumberFormat::isDateTime(code)) {
                step = 1;
                series = true;
            }
        }

        const int targetLength = vertical ? target.rowCount() : target.columnCount();
        for (int k = 0; k < targetLength - length; ++k) {
            // k-th new cell beyond the source, in fill direction.
            const int offset = k + 1;
            CellPosition pos;
            if (vertical) {
                pos = CellPosition(forward ? source.bottom + offset : source.top - offset, source.left + line);
            } else {
                pos = CellPosition(source.top + line, forward ? source.right + offset : source.left - offset);
            }
            const int patternIndex = forward ? k % length : (length - 1 - k % length);
            const Cell *pattern = cells[patternIndex];
            Cell cell = pattern ? *pattern : Cell();
            const CellPosition from = sourceAt(patternIndex);

            if (series) {
                const double base = forward ? cells.last()->value.asNumber() : cells.first()->value.asNumber();
                cell.value = Value::number(base + (forward ? 1 : -1) * step * offset);
            } else if (cell.hasFormula()) {
                cell.formula = Formula::translate(cell.formula, pos.row - from.row, pos.column - from.column);
            } else if (cell.value.isText() && length == 1) {
                QStringList names;
                const int idx = sequenceIndex(cell.value.asText(), names);
                QString prefix;
                qint64 number;
                int width;
                if (idx >= 0) {
                    const int n = int(names.size());
                    cell.value = Value::text(names[((idx + (forward ? offset : -offset)) % n + n) % n]);
                } else if (splitTrailingNumber(cell.value.asText(), prefix, number, width)) {
                    const qint64 next = std::max<qint64>(0, number + (forward ? offset : -offset));
                    cell.value = Value::text(prefix + QStringLiteral("%1").arg(next, width, 10, QLatin1Char('0')));
                }
            }
            changes.append({pos.row, pos.column, cell});
        }
    }
    wb->setCells(m_sheet, changes, i18nc("@action undo text", "AutoFill"));
}

void MainWindow::fillSelectionWith(const QString &text)
{
    // Ctrl+Enter: enter the same input into every selected cell (formulas adjust relatively).
    Workbook *wb = m_document->workbook();
    const CellPosition anchor = activeCell();
    QList<Workbook::CellChange> changes;
    for (const CellRange &range : selection()) {
        const CellRange r = qint64(range.rowCount()) * range.columnCount() > 100000 ? CellRange(anchor) : range;
        for (int row = r.top; row <= r.bottom; ++row) {
            for (int col = r.left; col <= r.right; ++col) {
                QString input = text;
                if (text.startsWith(u'=')) {
                    input = u'=' + Formula::translate(text.mid(1), row - anchor.row, col - anchor.column);
                }
                const Cell *existing = m_sheet->cell(row, col);
                Cell cell = existing ? *existing : Cell();
                if (input.startsWith(u'=') && input.size() > 1) {
                    cell.formula = input.mid(1);
                    cell.value = Value();
                } else {
                    wb->setCellInput(m_sheet, row, col, input);
                    continue;
                }
                changes.append({row, col, cell});
            }
        }
    }
    wb->setCells(m_sheet, changes, i18nc("@action undo text", "Fill"));
}

void MainWindow::autoSum(const QString &function)
{
    m_view->commitEditing();
    Workbook *wb = m_document->workbook();
    const CellRange range = m_view->activeRange();
    auto isNumber = [&](int r, int c) {
        const Value v = wb->cellValue(m_sheet, r, c);
        return v.isNumber();
    };

    if (!range.isSingleCell()) {
        // Totals below each selected column, as Microsoft Excel does for a selected block of numbers.
        QList<Workbook::CellChange> changes;
        for (int c = range.left; c <= range.right; ++c) {
            Cell cell;
            cell.formula = QStringLiteral("%1(%2)").arg(function, CellRange(range.top, c, range.bottom, c).toString());
            const Cell *existing = m_sheet->cell(range.bottom + 1, c);
            cell.styleId = existing ? existing->styleId : 0;
            changes.append({range.bottom + 1, c, cell});
        }
        wb->setCells(m_sheet, changes, i18nc("@action undo text", "AutoSum"));
        return;
    }

    const CellPosition pos = range.topLeft();
    CellRange sumRange;
    int r = pos.row - 1;
    int top = pos.row;
    while (r >= 0 && isNumber(r, pos.column)) {
        top = r--;
    }
    if (top < pos.row) {
        sumRange = CellRange(top, pos.column, pos.row - 1, pos.column);
    } else {
        int c = pos.column - 1;
        int left = pos.column;
        while (c >= 0 && isNumber(pos.row, c)) {
            left = c--;
        }
        if (left < pos.column) {
            sumRange = CellRange(pos.row, left, pos.row, pos.column - 1);
        }
    }
    const QString formula = u'=' + function + u'(' + (sumRange.isValid() ? sumRange.toString() : QString()) + u')';
    m_view->startEditing(true, formula);
    if (CellEditor *editor = m_view->activeEditor()) {
        editor->setCursorPosition(int(formula.size()) - 1);
        // Select the proposed range so typing or clicking replaces it, as in Microsoft Excel.
        if (sumRange.isValid()) {
            editor->setSelection(int(function.size()) + 2, int(sumRange.toString().size()));
        }
    }
}

void MainWindow::insertFunction(const QString &name)
{
    QString function = name;
    if (function.isEmpty()) {
        InsertFunctionDialog dialog(this);
        if (dialog.exec() != QDialog::Accepted) {
            return;
        }
        function = dialog.selectedFunction();
    }
    if (function.isEmpty()) {
        return;
    }
    if (CellEditor *editor = m_view->activeEditor()) {
        editor->insert(function + u'(');
        return;
    }
    const QString text = u'=' + function + QStringLiteral("()");
    m_view->startEditing(true, text);
    if (CellEditor *editor = m_view->activeEditor()) {
        editor->setCursorPosition(int(text.size()) - 1);
        editor->setEnterMode(false);
    }
}

// ---- Rows, columns, sheets ----

void MainWindow::insertRowsOrColumns(bool rows, bool insert)
{
    m_view->commitEditing();
    Workbook *wb = m_document->workbook();
    const CellRange r = m_view->activeRange();
    if (rows) {
        insert ? wb->insertRows(m_sheet, r.top, r.rowCount()) : wb->removeRows(m_sheet, r.top, r.rowCount());
    } else {
        insert ? wb->insertColumns(m_sheet, r.left, r.columnCount()) : wb->removeColumns(m_sheet, r.left, r.columnCount());
    }
}

void MainWindow::insertOrDeleteCellsDialog(bool insert)
{
    const CellRange r = m_view->activeRange();
    if (r.columnCount() == SheetLimits::MaxColumns) {
        insertRowsOrColumns(true, insert);
        return;
    }
    if (r.rowCount() == SheetLimits::MaxRows) {
        insertRowsOrColumns(false, insert);
        return;
    }
    QDialog dialog(this);
    dialog.setWindowTitle(insert ? i18nc("@title:window", "Insert") : i18nc("@title:window", "Delete"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *row = new QRadioButton(i18nc("@option:radio", "Entire &row"), &dialog);
    auto *column = new QRadioButton(i18nc("@option:radio", "Entire &column"), &dialog);
    row->setChecked(true);
    layout->addWidget(row);
    layout->addWidget(column);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    if (dialog.exec() == QDialog::Accepted) {
        insertRowsOrColumns(row->isChecked(), insert);
    }
}

void MainWindow::insertSheet()
{
    // Shift+F11 inserts before the current sheet, like Microsoft Excel.
    Sheet *s = m_document->workbook()->insertSheet(m_document->workbook()->indexOf(m_sheet));
    setCurrentSheet(s);
}

void MainWindow::deleteSheet(Sheet *sheet)
{
    Workbook *wb = m_document->workbook();
    if (wb->sheetCount() <= 1) {
        KMessageBox::information(this, i18n("A workbook must contain at least one visible worksheet."));
        return;
    }
    if (sheet->usedRange().isValid()
        && KMessageBox::warningContinueCancel(this,
                                              i18n("The sheet \"%1\" will be deleted. You can undo this.", sheet->name()),
                                              i18nc("@title:window", "Delete Sheet"),
                                              KStandardGuiItem::del())
            != KMessageBox::Continue) {
        return;
    }
    wb->removeSheet(sheet);
}

void MainWindow::renameSheet(Sheet *sheet)
{
    bool ok = false;
    QString name = sheet->name();
    while (true) {
        name = QInputDialog::getText(this, i18nc("@title:window", "Rename Sheet"), i18nc("@label:textbox", "Sheet name:"), QLineEdit::Normal, name, &ok);
        if (!ok || name == sheet->name()) {
            return;
        }
        if (!Workbook::isValidSheetName(name)) {
            KMessageBox::error(this, i18n("Sheet names must be 1–31 characters long and cannot contain : \\ / ? * [ or ]."));
            continue;
        }
        if (Sheet *other = m_document->workbook()->sheetByName(name); other && other != sheet) {
            KMessageBox::error(this, i18n("That name is already taken. Try a different one."));
            continue;
        }
        break;
    }
    m_document->workbook()->renameSheet(sheet, name);
}

void MainWindow::setTabColor(Sheet *sheet)
{
    const QColor color = QColorDialog::getColor(sheet->tabColor().isValid() ? sheet->tabColor() : QColor(0x70AD47), this, i18nc("@title:window", "Tab Color"));
    if (color.isValid()) {
        m_document->workbook()->setSheetTabColor(sheet, color);
    }
}

void MainWindow::unhideSheet()
{
    Workbook *wb = m_document->workbook();
    QStringList hidden;
    for (int i = 0; i < wb->sheetCount(); ++i) {
        if (wb->sheet(i)->isHidden()) {
            hidden.append(wb->sheet(i)->name());
        }
    }
    if (hidden.isEmpty()) {
        return;
    }
    bool ok = false;
    const QString name = QInputDialog::getItem(this, i18nc("@title:window", "Unhide"), i18nc("@label:listbox", "Unhide sheet:"), hidden, 0, false, &ok);
    if (ok) {
        Sheet *s = wb->sheetByName(name);
        wb->setSheetHidden(s, false);
        setCurrentSheet(s);
    }
}

void MainWindow::sheetContextMenu(Sheet *sheet, const QPoint &globalPos)
{
    setCurrentSheet(sheet);
    QMenu menu(this);
    menu.addAction(action(QStringLiteral("insert_sheet")));
    menu.addAction(action(QStringLiteral("delete_sheet")));
    menu.addAction(action(QStringLiteral("rename_sheet")));
    menu.addAction(action(QStringLiteral("sheet_tab_color")));
    menu.addSeparator();
    menu.addAction(action(QStringLiteral("hide_sheet")));
    menu.addAction(action(QStringLiteral("unhide_sheet")));
    menu.exec(globalPos);
}

void MainWindow::cellContextMenu(const QPoint &pos)
{
    QMenu menu(this);
    for (const QString &name : {QStringLiteral("edit_cut"), QStringLiteral("edit_copy"), QStringLiteral("edit_paste"), QStringLiteral("edit_paste_special")}) {
        menu.addAction(action(name));
    }
    menu.addSeparator();
    menu.addAction(action(QStringLiteral("insert_cells")));
    menu.addAction(action(QStringLiteral("delete_cells")));
    menu.addAction(action(QStringLiteral("edit_clear_contents")));
    menu.addSeparator();
    QMenu *sort = menu.addMenu(QIcon::fromTheme(QStringLiteral("view-sort")), i18nc("@title:menu", "Sort"));
    sort->addAction(action(QStringLiteral("sort_ascending")));
    sort->addAction(action(QStringLiteral("sort_descending")));
    menu.addSeparator();
    menu.addAction(action(QStringLiteral("format_cells")));
    menu.exec(m_view->viewport()->mapToGlobal(pos));
}

void MainWindow::headerContextMenu(Qt::Orientation orientation, int section, const QPoint &globalPos)
{
    if (section < 0) {
        return;
    }
    bool selected = false;
    for (const CellRange &r : selection()) {
        selected |= orientation == Qt::Horizontal ? (r.rowCount() == SheetLimits::MaxRows && r.left <= section && section <= r.right)
                                                  : (r.columnCount() == SheetLimits::MaxColumns && r.top <= section && section <= r.bottom);
    }
    if (!selected) {
        m_view->selectRange(orientation == Qt::Horizontal ? CellRange(0, section, SheetLimits::MaxRows - 1, section)
                                                          : CellRange(section, 0, section, SheetLimits::MaxColumns - 1));
    }
    QMenu menu(this);
    for (const QString &name : {QStringLiteral("edit_cut"), QStringLiteral("edit_copy"), QStringLiteral("edit_paste")}) {
        menu.addAction(action(name));
    }
    menu.addSeparator();
    const bool columns = orientation == Qt::Horizontal;
    menu.addAction(action(columns ? QStringLiteral("insert_columns") : QStringLiteral("insert_rows")));
    menu.addAction(action(columns ? QStringLiteral("delete_columns") : QStringLiteral("delete_rows")));
    menu.addAction(action(QStringLiteral("edit_clear_contents")));
    menu.addSeparator();
    menu.addAction(action(QStringLiteral("format_cells")));
    menu.addAction(action(columns ? QStringLiteral("column_width") : QStringLiteral("row_height")));
    menu.addAction(action(columns ? QStringLiteral("hide_columns") : QStringLiteral("hide_rows")));
    menu.addAction(action(columns ? QStringLiteral("unhide_columns") : QStringLiteral("unhide_rows")));
    menu.exec(globalPos);
}

void MainWindow::freezePanes(int rows, int columns)
{
    m_view->commitEditing();
    m_document->workbook()->modifySheet(
        m_sheet,
        [rows, columns](Sheet *s) {
            s->setFrozen(rows, columns);
        },
        rows || columns ? i18nc("@action undo text", "Freeze Panes") : i18nc("@action undo text", "Unfreeze Panes"));
    updateActionsForCell();
}

void MainWindow::columnWidthDialog()
{
    const CellRange r = m_view->activeRange();
    bool ok = false;
    // Microsoft Excel measures column width in characters of the default font.
    const double current = std::round((m_sheet->columnWidth(r.left) / 0.75 - 5.0) / 7.0 * 100.0) / 100.0;
    const double width =
        QInputDialog::getDouble(this, i18nc("@title:window", "Column Width"), i18nc("@label:spinbox", "Column width:"), current, 0, 255, 2, &ok);
    if (!ok) {
        return;
    }
    QList<int> columns;
    for (int c = r.left; c <= r.right && columns.size() < 16384; ++c) {
        columns.append(c);
    }
    m_document->workbook()->setColumnWidths(m_sheet, columns, (width * 7.0 + 5.0) * 0.75);
}

void MainWindow::rowHeightDialog()
{
    const CellRange r = m_view->activeRange();
    bool ok = false;
    const double height = QInputDialog::getDouble(this,
                                                  i18nc("@title:window", "Row Height"),
                                                  i18nc("@label:spinbox", "Row height (points):"),
                                                  m_sheet->rowHeight(r.top),
                                                  0,
                                                  409,
                                                  2,
                                                  &ok);
    if (!ok) {
        return;
    }
    QList<int> rows;
    for (int row = r.top; row <= r.bottom && rows.size() < 100000; ++row) {
        rows.append(row);
    }
    m_document->workbook()->setRowHeights(m_sheet, rows, height);
}

void MainWindow::autoFitColumns(const QList<int> &columns)
{
    const CellRange used = m_sheet->usedRange();
    if (!used.isValid()) {
        return;
    }
    const double ppp = m_view->pixelsPerPoint();
    QHash<int, double> widths;
    m_sheet->forEachCellIn(CellRange(used.top, 0, used.bottom, SheetLimits::MaxColumns - 1), [&](int r, int c, const Cell &cell) {
        if (!columns.contains(c) || !cell.hasContent() || m_sheet->mergeAt(r, c).isValid()) {
            return;
        }
        const QSize hint = m_view->itemDelegate()->sizeHint(QStyleOptionViewItem(), m_model->index(r, c));
        widths[c] = std::max(widths.value(c), hint.width() / ppp);
    });
    // Group equal widths into single undo steps would complicate things; one step for all.
    m_document->workbook()->modifySheet(
        m_sheet,
        [widths](Sheet *s) {
            for (auto it = widths.cbegin(); it != widths.cend(); ++it) {
                s->setColumnWidth(it.key(), it.value());
            }
        },
        i18nc("@action undo text", "AutoFit Column Width"));
}

void MainWindow::autoFitRows()
{
    const CellRange r = m_view->activeRange();
    m_document->workbook()->modifySheet(
        m_sheet,
        [r](Sheet *s) {
            for (int row = r.top; row <= r.bottom && row < r.top + 100000; ++row) {
                s->resetRowHeight(row);
            }
        },
        i18nc("@action undo text", "AutoFit Row Height"));
}

void MainWindow::hideRowsOrColumns(bool rows, bool hide)
{
    const CellRange r = m_view->activeRange();
    QList<int> indexes;
    if (rows) {
        for (int i = r.top; i <= r.bottom && indexes.size() < 100000; ++i) {
            indexes.append(i);
        }
        if (!hide && r.isSingleCell() && r.top > 0) {
            indexes.prepend(r.top - 1);
        }
        m_document->workbook()->setRowsHidden(m_sheet, indexes, hide);
    } else {
        for (int i = r.left; i <= r.right; ++i) {
            indexes.append(i);
        }
        if (!hide && r.isSingleCell() && r.left > 0) {
            indexes.prepend(r.left - 1);
        }
        m_document->workbook()->setColumnsHidden(m_sheet, indexes, hide);
    }
}

void MainWindow::mergeCells(int mode)
{
    m_view->commitEditing();
    Workbook *wb = m_document->workbook();
    const CellRange r = m_view->activeRange();
    const CellPosition pos = activeCell();
    if (mode == 3 || (mode == 0 && m_sheet->mergeAt(pos.row, pos.column).isValid())) {
        wb->unmergeCells(m_sheet, r);
        return;
    }
    // Warn when data other than the upper-left value would be lost, like Microsoft Excel.
    int values = 0;
    m_sheet->forEachCellIn(r, [&](int, int, const Cell &cell) {
        values += cell.hasContent() ? 1 : 0;
    });
    if (values > 1
        && KMessageBox::warningContinueCancel(this,
                                              i18n("Merging cells only keeps the upper-left value and discards other values."),
                                              i18nc("@title:window", "Merge Cells"))
            != KMessageBox::Continue) {
        return;
    }
    if (mode == 1) {
        for (int row = r.top; row <= r.bottom; ++row) {
            wb->mergeCells(m_sheet, CellRange(row, r.left, row, r.right), false);
        }
    } else {
        wb->mergeCells(m_sheet, r, mode == 0);
    }
}

CellRange MainWindow::sortRange(bool *hasHeader) const
{
    const CellPosition active = activeCell();
    // Inside a filter, sorting is about the filter's rows; its first row holds the headers.
    const AutoFilter &filter = m_sheet->autoFilter();
    if (filter.isValid() && filter.range.contains(active) && m_view->activeRange().isSingleCell()) {
        *hasHeader = true;
        return CellRange(filter.range.top, filter.range.left, std::min(filter.range.bottom, m_sheet->usedRange().bottom), filter.range.right);
    }
    CellRange r = m_view->activeRange();
    if (r.isSingleCell()) {
        // The block of data around the active cell.
        r = m_sheet->currentRegion(active);
        if (!r.isValid()) {
            return {};
        }
    }
    // Header detection: the first row is text while the column below holds numbers, or the first row is bold.
    const int column = std::clamp(active.column, r.left, r.right);
    const Cell *first = m_sheet->cell(r.top, column);
    const Cell *second = m_sheet->cell(r.top + 1, column);
    *hasHeader = first && first->value.isText() && ((second && !second->value.isText()) || m_document->workbook()->format(first->styleId).bold);
    return r;
}

void MainWindow::sortSelection(bool ascending)
{
    m_view->commitEditing();
    bool header = false;
    const CellRange r = sortRange(&header);
    if (!r.isValid()) {
        return;
    }
    m_document->workbook()->sortRange(m_sheet, r, std::clamp(activeCell().column, r.left, r.right), ascending, header);
}

void MainWindow::customSort()
{
    m_view->commitEditing();
    bool header = false;
    const CellRange r = sortRange(&header);
    if (!r.isValid()) {
        return;
    }
    SortDialog dialog(m_document->workbook(), m_sheet, r, header, activeCell().column, this);
    if (dialog.exec() == QDialog::Accepted) {
        m_document->workbook()->sortRange(m_sheet, r, dialog.keys(), dialog.hasHeader());
    }
}

void MainWindow::toggleFilter()
{
    m_view->commitEditing();
    Workbook *workbook = m_document->workbook();
    if (m_sheet->autoFilter().isValid()) {
        workbook->setAutoFilter(m_sheet, CellRange());
        updateActionsForCell();
        return;
    }
    // The selection, or the block of data around the active cell.
    CellRange r = m_view->activeRange();
    if (r.isSingleCell()) {
        r = m_sheet->currentRegion(activeCell());
    } else {
        r = r.intersected(m_sheet->usedRange());
    }
    if (!r.isValid()) {
        updateActionsForCell(); // untick the action again
        KMessageBox::information(this, i18nc("@info", "There is no data to filter here. Select a cell inside your data and try again."));
        return;
    }
    workbook->setAutoFilter(m_sheet, r);
}

void MainWindow::showFilterResult()
{
    if (!m_sheet->autoFilter().isFiltered()) {
        return;
    }
    const QPair<int, int> counts = m_document->workbook()->filterRecordCounts(m_sheet);
    m_statusBar->setModeText(i18ncp("@info:status rows shown by a filter", "%2 of %1 record found", "%2 of %1 records found", counts.first, counts.second));
}

void MainWindow::showFilterMenu(int column, const QRect &cell)
{
    Workbook *workbook = m_document->workbook();
    Sheet *sheet = m_sheet;
    auto *popup = new FilterPopup(workbook, sheet, column, this);
    connect(popup, &FilterPopup::sortRequested, this, [this, workbook, sheet, column](bool ascending) {
        const CellRange &range = sheet->autoFilter().range;
        workbook->sortRange(sheet, CellRange(range.top, range.left, std::min(range.bottom, sheet->usedRange().bottom), range.right), column, ascending, true);
    });
    connect(popup, &FilterPopup::clearRequested, this, [this, workbook, sheet, column] {
        workbook->setFilterColumn(sheet, column, nullptr);
        m_statusBar->setModeText(i18nc("@info:status cell mode", "Ready"));
    });
    connect(popup, &FilterPopup::filterChosen, this, [this, workbook, sheet, column](const FilterColumn &filter) {
        workbook->setFilterColumn(sheet, column, &filter);
        showFilterResult();
    });
    connect(popup, &FilterPopup::customRequested, this, [this, column](int first, int second, bool matchAll) {
        customFilter(column, first, second, matchAll);
    });
    popup->popup(cell);
}

void MainWindow::customFilter(int column, int first, int second, bool matchAll)
{
    Workbook *workbook = m_document->workbook();
    const AutoFilter &filter = m_sheet->autoFilter();
    if (!filter.isValid()) {
        return;
    }
    QString name = workbook->displayText(m_sheet, filter.range.top, column);
    if (name.isEmpty()) {
        name = i18nc("@item a sheet column", "Column %1", CellReference::columnName(column));
    }
    // The column's values, for the value boxes, and its number format, for dates.
    QStringList values;
    QSet<QString> seen;
    QString numberFormat;
    const int bottom = std::min(filter.range.bottom, m_sheet->usedRange().bottom);
    for (int r = filter.range.top + 1; r <= bottom && values.size() < 1000; ++r) {
        const QString text = workbook->displayText(m_sheet, r, column);
        if (text.isEmpty()) {
            continue;
        }
        if (numberFormat.isEmpty()) {
            numberFormat = workbook->format(m_sheet->cell(r, column)->styleId).numberFormat;
        }
        if (!seen.contains(text.toCaseFolded())) {
            seen.insert(text.toCaseFolded());
            values.append(text);
        }
    }
    CustomFilterDialog dialog(name, values, numberFormat, workbook->date1904(), this);
    const FilterColumn *current = filter.columnFilter(column);
    using C = CustomFilterDialog::Comparison;
    if (C(first) != C::None) {
        dialog.setComparisons(C(first), C(second), matchAll);
    } else if (current && current->type == FilterColumn::Type::Custom) {
        dialog.setFilter(*current);
    }
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const FilterColumn chosen = dialog.filter();
    if (chosen.criteria.isEmpty()) {
        workbook->setFilterColumn(m_sheet, column, nullptr);
    } else {
        workbook->setFilterColumn(m_sheet, column, &chosen);
        showFilterResult();
    }
}

void MainWindow::removeDuplicates()
{
    CellRange r = m_view->activeRange();
    if (r.isSingleCell()) {
        r = m_sheet->usedRange();
    }
    if (!r.isValid()) {
        return;
    }
    Workbook *wb = m_document->workbook();
    QSet<QString> seen;
    QList<int> duplicates;
    for (int row = r.top; row <= r.bottom; ++row) {
        QStringList key;
        for (int c = r.left; c <= r.right; ++c) {
            key.append(wb->cellValue(m_sheet, row, c).toText().toLower());
        }
        const QString joined = key.join(QChar(0x1f));
        if (seen.contains(joined)) {
            duplicates.append(row);
        } else {
            seen.insert(joined);
        }
    }
    if (duplicates.isEmpty()) {
        KMessageBox::information(this, i18n("No duplicate values found."), i18nc("@title:window", "Remove Duplicates"));
        return;
    }
    // Move the unique rows up within the range and clear the rest.
    QList<Workbook::CellChange> changes;
    int target = r.top;
    for (int row = r.top; row <= r.bottom; ++row) {
        if (duplicates.contains(row)) {
            continue;
        }
        if (target != row) {
            for (int c = r.left; c <= r.right; ++c) {
                const Cell *from = m_sheet->cell(row, c);
                Cell cell = from ? *from : Cell();
                if (cell.hasFormula()) {
                    cell.formula = Formula::translate(cell.formula, target - row, 0);
                }
                changes.append({target, c, cell});
            }
        }
        ++target;
    }
    for (int row = target; row <= r.bottom; ++row) {
        for (int c = r.left; c <= r.right; ++c) {
            changes.append({row, c, Cell()});
        }
    }
    wb->setCells(m_sheet, changes, i18nc("@action undo text", "Remove Duplicates"));
    KMessageBox::information(this,
                             i18np("%1 duplicate value found and removed; %2 unique values remain.",
                                   "%1 duplicate values found and removed; %2 unique values remain.",
                                   int(duplicates.size()),
                                   int(seen.size())),
                             i18nc("@title:window", "Remove Duplicates"));
}

// ---- Find & Replace (Microsoft Excel-style dialog; see core/search.h) ----

FindReplaceDialog *MainWindow::findDialog()
{
    if (m_findDialog) {
        return m_findDialog;
    }
    m_findDialog = new FindReplaceDialog(this);
    connect(m_findDialog, &FindReplaceDialog::findNextRequested, this, &MainWindow::findNext);
    connect(m_findDialog, &FindReplaceDialog::findAllRequested, this, [this] {
        m_findDialog->setResults(Search::findAll(m_document->workbook(), m_sheet, m_findDialog->options()));
    });
    connect(m_findDialog, &FindReplaceDialog::matchActivated, this, [this](const Search::Match &match) {
        if (m_document->workbook()->indexOf(match.sheet) >= 0) {
            setCurrentSheet(match.sheet);
            m_view->setCurrentCell(match.position);
        }
    });
    connect(m_findDialog, &FindReplaceDialog::replaceRequested, this, [this] {
        // Replace the active cell if it matches, then move to the next match (Microsoft Excel behaviour).
        const Search::Options options = m_findDialog->options();
        const CellPosition pos = activeCell();
        const Cell *cell = m_sheet->cell(pos);
        if (cell && Search::matches(cell->inputText(), options)) {
            replaceCellText(m_sheet, pos, Search::replaced(cell->inputText(), m_findDialog->replacement(), options));
        }
        findNext(false);
    });
    connect(m_findDialog, &FindReplaceDialog::replaceAllRequested, this, [this] {
        const Search::Options options = m_findDialog->options();
        const QList<Search::Match> matches = Search::findAll(m_document->workbook(), m_sheet, options);
        // One undo step per sheet.
        QHash<Sheet *, QList<Workbook::CellChange>> changes;
        for (const Search::Match &m : matches) {
            const QString updated = Search::replaced(m.text, m_findDialog->replacement(), options);
            const InputParser::Result parsed = InputParser::parse(updated, QLocale(), m_document->workbook()->date1904());
            Cell cell = *m.sheet->cell(m.position);
            cell.formula = parsed.formula;
            cell.value = parsed.value;
            changes[m.sheet].append({m.position.row, m.position.column, cell});
        }
        for (auto it = changes.cbegin(); it != changes.cend(); ++it) {
            m_document->workbook()->setCells(it.key(), it.value(), i18nc("@action undo text", "Replace All"));
        }
        m_findDialog->setStatus(i18np("All done. Kolumn made %1 replacement.", "All done. Kolumn made %1 replacements.", int(matches.size())));
    });
    return m_findDialog;
}

void MainWindow::replaceCellText(Sheet *sheet, const CellPosition &pos, const QString &text)
{
    const InputParser::Result parsed = InputParser::parse(text, QLocale(), m_document->workbook()->date1904());
    Cell cell = *sheet->cell(pos);
    cell.formula = parsed.formula;
    cell.value = parsed.value;
    m_document->workbook()->setCells(sheet, {{pos.row, pos.column, cell}}, i18nc("@action undo text", "Replace"));
}

void MainWindow::find()
{
    findDialog()->showFind();
}

void MainWindow::replace()
{
    findDialog()->showReplace();
}

void MainWindow::findNext(bool backwards)
{
    FindReplaceDialog *dialog = findDialog();
    if (dialog->options().pattern.isEmpty()) {
        dialog->showFind();
        return;
    }
    const Search::Match match = Search::findNext(m_document->workbook(), m_sheet, activeCell(), dialog->options(), backwards);
    if (!match.sheet) {
        dialog->setStatus(i18n("Kolumn cannot find what you are searching for."));
        return;
    }
    dialog->setStatus(QString());
    setCurrentSheet(match.sheet);
    m_view->setCurrentCell(match.position);
}

void MainWindow::goTo(const QString &reference)
{
    QString ref = reference;
    Sheet *target = m_sheet;
    const qsizetype bang = ref.lastIndexOf(u'!');
    if (bang > 0) {
        QString name = ref.left(bang);
        if (name.startsWith(u'\'') && name.endsWith(u'\'')) {
            name = name.mid(1, name.size() - 2).replace(QStringLiteral("''"), QStringLiteral("'"));
        }
        target = m_document->workbook()->sheetByName(name);
        ref = ref.mid(bang + 1);
    }
    const CellRange range = CellRange::fromString(ref);
    if (!target || !range.isValid()) {
        KMessageBox::error(this, i18n("Reference isn't valid."), i18nc("@title:window", "Go To"));
        return;
    }
    setCurrentSheet(target);
    if (range.isSingleCell()) {
        m_view->setCurrentCell(range.topLeft());
    } else {
        m_view->selectRange(range);
    }
    m_view->setFocus();
}

void MainWindow::zoomDialog()
{
    bool ok = false;
    const int zoom = QInputDialog::getInt(this, i18nc("@title:window", "Zoom"), i18nc("@label:spinbox", "Magnification (%):"), m_view->zoom(), 10, 400, 5, &ok);
    if (ok) {
        m_view->setZoom(zoom);
    }
}

void MainWindow::insertSymbol()
{
    // KCharSelect is KDE's character picker (also used by KCharSelect and Kate).
    QDialog dialog(this);
    dialog.setWindowTitle(i18nc("@title:window", "Symbol"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *select = new KCharSelect(&dialog,
                                   nullptr,
                                   KCharSelect::SearchLine | KCharSelect::FontCombo | KCharSelect::BlockCombos | KCharSelect::CharacterTable
                                       | KCharSelect::DetailBrowser | KCharSelect::HistoryButtons);
    layout->addWidget(select);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    buttons->button(QDialogButtonBox::Ok)->setText(i18nc("@action:button", "Insert"));
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(select, &KCharSelect::codePointSelected, &dialog, &QDialog::accept);
    layout->addWidget(buttons);
    dialog.resize(700, 500);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const char32_t codePoint = select->currentCodePoint();
    const QString ch = QString::fromUcs4(&codePoint, 1);
    if (CellEditor *editor = m_view->activeEditor()) {
        editor->insert(ch);
    } else {
        m_view->startEditing(false);
        if (CellEditor *e = m_view->activeEditor()) {
            e->end(false);
            e->insert(ch);
        }
    }
}

void MainWindow::insertDateTime(bool time)
{
    const QLocale locale;
    const QString text =
        time ? locale.toString(QTime::currentTime(), QStringLiteral("H:mm")) : locale.toString(QDate::currentDate(), locale.dateFormat(QLocale::ShortFormat));
    if (CellEditor *editor = m_view->activeEditor()) {
        editor->insert(text);
        return;
    }
    const CellPosition pos = activeCell();
    m_document->workbook()->setCellInput(m_sheet, pos.row, pos.column, text);
}

void MainWindow::spellCheck()
{
#if HAVE_SONNET
    // Check every text cell in turn with Sonnet, KDE's spell-checking framework.
    struct Session {
        QList<CellPosition> cells;
        int index = -1;
    };
    auto session = std::make_shared<Session>();
    for (auto it = m_sheet->cells().cbegin(); it != m_sheet->cells().cend(); ++it) {
        if (!it.value().hasFormula() && it.value().value.isText()) {
            session->cells.append(Sheet::positionFromKey(it.key()));
        }
    }
    std::sort(session->cells.begin(), session->cells.end(), [](const CellPosition &a, const CellPosition &b) {
        return a.row != b.row ? a.row < b.row : a.column < b.column;
    });
    if (session->cells.isEmpty()) {
        KMessageBox::information(this, i18n("There is no text to check."), i18nc("@title:window", "Spelling"));
        return;
    }
    auto *dialog = new Sonnet::Dialog(new Sonnet::BackgroundChecker(this), this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    auto next = std::make_shared<std::function<void()>>();
    *next = [this, dialog, session, next] {
        ++session->index;
        if (session->index >= session->cells.size()) {
            dialog->close();
            KMessageBox::information(this, i18n("The spelling check is complete."), i18nc("@title:window", "Spelling"));
            return;
        }
        const CellPosition p = session->cells[session->index];
        m_view->setCurrentCell(p);
        dialog->setBuffer(m_sheet->cell(p) ? m_sheet->cell(p)->value.asText() : QString());
    };
    connect(dialog, &Sonnet::Dialog::spellCheckDone, this, [this, session, next](const QString &buffer) {
        const CellPosition p = session->cells.value(session->index);
        const Cell *cell = m_sheet->cell(p);
        if (cell && cell->value.isText() && cell->value.asText() != buffer) {
            Cell updated = *cell;
            updated.value = Value::text(buffer);
            m_document->workbook()->setCells(m_sheet, {{p.row, p.column, updated}}, i18nc("@action undo text", "Spelling"));
        }
        (*next)();
    });
    dialog->show();
    (*next)();
#endif
}

void MainWindow::checkAccessibility(bool showPane)
{
    const QList<AccessibilityChecker::Issue> issues = AccessibilityChecker::check(m_document->workbook());
    int significant = 0;
    for (const auto &issue : issues) {
        significant += issue.severity != AccessibilityChecker::Issue::Severity::Tip ? 1 : 0;
    }
    m_statusBar->setAccessibilityIssues(significant);
    if (!showPane && !m_accessibilityDock) {
        return;
    }
    if (!m_accessibilityDock) {
        m_accessibilityDock = new QDockWidget(i18nc("@title:window", "Accessibility"), this);
        m_accessibilityDock->setObjectName(QStringLiteral("accessibilityDock"));
        m_accessibilityPane = new AccessibilityPane(m_accessibilityDock);
        m_accessibilityDock->setWidget(m_accessibilityPane);
        addDockWidget(Qt::RightDockWidgetArea, m_accessibilityDock);
        connect(m_accessibilityPane, &AccessibilityPane::issueActivated, this, [this](Sheet *sheet, const CellRange &range) {
            setCurrentSheet(sheet);
            if (range.isValid()) {
                m_view->selectRange(range);
            }
        });
    }
    m_accessibilityPane->setIssues(issues);
    if (showPane) {
        m_accessibilityDock->show();
        m_accessibilityDock->raise();
    }
}

void MainWindow::setPageSetup(const std::function<void(PageSetup &)> &modifier)
{
    PageSetup setup = m_sheet->pageSetup();
    modifier(setup);
    m_document->workbook()->modifySheet(
        m_sheet,
        [setup](Sheet *s) {
            s->setPageSetup(setup);
        },
        i18nc("@action undo text", "Page Setup"));
}

void MainWindow::commitFormulaBar(const QString &text)
{
    if (CellEditor *editor = m_view->activeEditor()) {
        editor->setText(text);
        m_view->commitEditing();
    } else {
        const CellPosition pos = activeCell();
        const CellRange merge = m_sheet->mergeAt(pos.row, pos.column);
        const CellPosition anchor = merge.isValid() ? merge.topLeft() : pos;
        m_document->workbook()->setCellInput(m_sheet, anchor.row, anchor.column, text);
    }
    m_view->setFocus();
    updateFormulaBar();
}

void MainWindow::openFormatCells(int page)
{
    m_view->commitEditing();
    const CellPosition pos = activeCell();
    const CellFormat initial = activeFormat();
    FormatCellsDialog dialog(initial,
                             m_document->workbook()->cellValue(m_sheet, pos.row, pos.column),
                             m_model->defaultFont(),
                             m_document->workbook()->date1904(),
                             this);
    if (page >= 0) {
        dialog.setCurrentPage(FormatCellsDialog::Page(page));
    }
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const CellFormat edited = dialog.format();
    applyFormat(
        [initial, edited](CellFormat &f) {
            FormatCellsDialog::applyChanges(f, initial, edited);
        },
        i18nc("@action undo text", "Format Cells"));

    const FormatCellsDialog::BorderEdits borders = dialog.borderEdits();
    if (borders.changed) {
        applyBorders(QStringLiteral("none"));
        if (borders.top) {
            applyBorders(QStringLiteral("top"), borders.line);
        }
        if (borders.bottom) {
            applyBorders(QStringLiteral("bottom"), borders.line);
        }
        if (borders.left) {
            applyBorders(QStringLiteral("left"), borders.line);
        }
        if (borders.right) {
            applyBorders(QStringLiteral("right"), borders.line);
        }
        if (borders.insideHorizontal || borders.insideVertical) {
            applyBorders(QStringLiteral("inside"), borders.line);
        }
    }
    if (dialog.mergeRequested()) {
        mergeCells(2);
    }
    updateFormulaBar();
}
