/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "workbook.h"

#include "formula/evaluator.h"
#include "inputparser.h"
#include "kolumn_core_debug.h"
#include "numberformat.h"

#include <KLocalizedString>

#include <QUndoCommand>
#include <QUndoStack>

#include <algorithm>

namespace
{

class SetCellsCommand : public QUndoCommand
{
public:
    SetCellsCommand(Workbook *workbook, Sheet *sheet, QList<Workbook::CellChange> before, QList<Workbook::CellChange> after, const QString &text)
        : QUndoCommand(text)
        , m_workbook(workbook)
        , m_sheet(sheet)
        , m_before(std::move(before))
        , m_after(std::move(after))
    {
    }

    void undo() override
    {
        m_workbook->applyCellsRaw(m_sheet, m_before);
    }

    void redo() override
    {
        m_workbook->applyCellsRaw(m_sheet, m_after);
    }

private:
    Workbook *m_workbook;
    Sheet *m_sheet;
    QList<Workbook::CellChange> m_before;
    QList<Workbook::CellChange> m_after;
};

class StateCommand : public QUndoCommand
{
public:
    StateCommand(Workbook *workbook, Workbook::State before, Workbook::State after, const QString &text)
        : QUndoCommand(text)
        , m_workbook(workbook)
        , m_before(std::move(before))
        , m_after(std::move(after))
    {
    }

    void undo() override
    {
        m_workbook->restoreState(m_before);
    }

    void redo() override
    {
        if (m_firstRedo) {
            // The operation has already been performed.
            m_firstRedo = false;
            return;
        }
        m_workbook->restoreState(m_after);
    }

private:
    Workbook *m_workbook;
    Workbook::State m_before;
    Workbook::State m_after;
    bool m_firstRedo = true;
};

/// Cells per range above which formatting is restricted to the used area.
constexpr qint64 LargeRangeThreshold = 200000;

} // namespace

Workbook::Workbook(QObject *parent)
    : QObject(parent)
    , m_undoStack(new QUndoStack(this))
{
    m_formats.append(CellFormat());
    m_formatIndex.insert(CellFormat(), 0);
}

Workbook::~Workbook() = default;

void Workbook::initializeEmpty()
{
    appendSheet(uniqueSheetName());
    m_properties.created = QDateTime::currentDateTime();
}

Sheet *Workbook::sheet(int index) const
{
    if (index < 0 || index >= sheetCount()) {
        return nullptr;
    }
    return m_sheets[index].get();
}

int Workbook::indexOf(const Sheet *sheet) const
{
    for (int i = 0; i < sheetCount(); ++i) {
        if (m_sheets[i].get() == sheet) {
            return i;
        }
    }
    return -1;
}

Sheet *Workbook::sheetByName(const QString &name) const
{
    for (const auto &s : m_sheets) {
        if (s->name().compare(name, Qt::CaseInsensitive) == 0) {
            return s.get();
        }
    }
    return nullptr;
}

Sheet *Workbook::appendSheet(const QString &name)
{
    m_sheets.push_back(std::make_shared<Sheet>(name));
    return m_sheets.back().get();
}

QString Workbook::uniqueSheetName(const QString &base) const
{
    // Microsoft Excel names new sheets "Sheet1", "Sheet2", … regardless of UI language;
    // we localise the stem to match the rest of the UI.
    const QString stem = base.isEmpty() ? i18nc("@item default worksheet name stem, followed by a number", "Sheet") : base;
    for (int i = 1;; ++i) {
        const QString candidate = stem + QString::number(i);
        if (!sheetByName(candidate)) {
            return candidate;
        }
    }
}

bool Workbook::isValidSheetName(const QString &name)
{
    // Same rules as Microsoft Excel: 1–31 characters, none of : \ / ? * [ ], not starting or ending with '.
    if (name.isEmpty() || name.size() > 31 || name.startsWith(u'\'') || name.endsWith(u'\'')) {
        return false;
    }
    for (const QChar ch : name) {
        if (QStringView(u":\\/?*[]").contains(ch)) {
            return false;
        }
    }
    return true;
}

const CellFormat &Workbook::format(int styleId) const
{
    if (styleId < 0 || styleId >= m_formats.size()) {
        return m_formats.first();
    }
    return m_formats[styleId];
}

int Workbook::internFormat(const CellFormat &format)
{
    const auto it = m_formatIndex.constFind(format);
    if (it != m_formatIndex.constEnd()) {
        return it.value();
    }
    const int id = int(m_formats.size());
    m_formats.append(format);
    m_formatIndex.insert(format, id);
    return id;
}

const CellFormat &Workbook::cellFormat(const Sheet *sheet, int row, int column) const
{
    const Cell *cell = sheet->cell(row, column);
    return format(cell ? cell->styleId : 0);
}

// ---- Evaluation ----

Value Workbook::cellValue(Sheet *sheet, int row, int column)
{
    const Cell *cell = sheet->cell(row, column);
    if (!cell) {
        return Value();
    }
    if (!cell->hasFormula() || cell->generation == m_generation) {
        return cell->value;
    }
    return evaluateCell(sheet, row, column, nullptr);
}

Value Workbook::evaluateCell(Sheet *sheet, int row, int column, Cell *)
{
    const QPair<const Sheet *, quint64> key(sheet, Sheet::key(row, column));
    if (m_evaluating.contains(key)) {
        // Circular reference: Microsoft Excel shows 0 and warns in the status bar.
        bool known = false;
        for (const auto &c : std::as_const(m_circular)) {
            known |= c.first == sheet && c.second == CellPosition(row, column);
        }
        if (!known) {
            m_circular.append({sheet, CellPosition(row, column)});
        }
        return Value::number(0);
    }

    Formula::NodePtr parsed;
    Value fileValue;
    bool hasFileValue = false;
    bool preferFileValue = false;
    {
        const Cell *cell = sheet->cell(row, column);
        if (!cell->parsed) {
            cell->parsed = Formula::parse(cell->formula);
        }
        parsed = cell->parsed;
        fileValue = cell->fileValue;
        hasFileValue = cell->hasFileValue;
        preferFileValue = cell->preferFileValue;
        if (cell->arrayInvalidated) {
            return Value::error(Value::Error::Value);
        }
    }

    m_evaluating.insert(key);
    Formula::Evaluator evaluator(this, sheet, row, column);
    Value result = evaluator.evaluate(*parsed);
    m_evaluating.remove(key);
    // Keep the result Microsoft Excel/LibreOffice stored when we cannot compute it ourselves:
    // array formulas, #NAME? (unknown function/name), or an error where the file has a value.
    if (hasFileValue && (preferFileValue || (result.isError() && (result.asError() == Value::Error::Name || !fileValue.isError())))) {
        result = fileValue;
    }

    // Re-fetch: the hash may have detached while evaluating dependencies.
    if (Cell *cell = sheet->mutableCell(row, column)) {
        cell->value = result;
        cell->generation = m_generation;
    }
    return result;
}

// ---- Dependency tracking ----

namespace
{
void collectReferences(const Formula::Node &node, Workbook *workbook, Sheet *formulaSheet, QList<QPair<Sheet *, CellRange>> &refs, bool &isVolatile)
{
    if (node.kind == Formula::Node::Kind::Reference && !node.reference.referenceError) {
        Sheet *target = node.reference.hasSheet ? workbook->sheetByName(node.reference.sheet) : formulaSheet;
        if (target) {
            refs.append({target, node.reference.range()});
        }
    } else if (node.kind == Formula::Node::Kind::Function) {
        const Formula::FunctionInfo *info = Formula::findFunction(node.text);
        if (info && info->volatileFunction) {
            isVolatile = true;
        }
    }
    for (const auto &child : node.children) {
        collectReferences(*child, workbook, formulaSheet, refs, isVolatile);
    }
}
}

void Workbook::indexFormula(Sheet *sheet, quint64 key)
{
    const Cell *cell = sheet->cell(Sheet::positionFromKey(key));
    if (!cell || !cell->hasFormula()) {
        return;
    }
    if (!cell->parsed) {
        cell->parsed = Formula::parse(cell->formula);
    }
    QList<QPair<Sheet *, CellRange>> refs;
    bool isVolatile = false;
    collectReferences(*cell->parsed, this, sheet, refs, isVolatile);
    const CellKey self(sheet, key);
    for (const auto &ref : std::as_const(refs)) {
        if (ref.second.isSingleCell()) {
            m_cellDependents[CellKey(ref.first, Sheet::key(ref.second.top, ref.second.left))].insert(self);
        } else {
            m_rangeDependencies.append({self, ref.first, ref.second});
        }
    }
    if (isVolatile) {
        m_volatileCells.insert(self);
    }
    m_precedents.insert(self, refs);
}

void Workbook::unindexFormula(const CellKey &formula)
{
    const auto it = m_precedents.constFind(formula);
    if (it == m_precedents.constEnd()) {
        return;
    }
    bool hadRanges = false;
    for (const auto &ref : it.value()) {
        if (ref.second.isSingleCell()) {
            const CellKey target(ref.first, Sheet::key(ref.second.top, ref.second.left));
            auto dep = m_cellDependents.find(target);
            if (dep != m_cellDependents.end()) {
                dep->remove(formula);
                if (dep->isEmpty()) {
                    m_cellDependents.erase(dep);
                }
            }
        } else {
            hadRanges = true;
        }
    }
    if (hadRanges) {
        m_rangeDependencies.removeIf([&formula](const RangeDependency &d) {
            return d.formula == formula;
        });
    }
    m_volatileCells.remove(formula);
    m_precedents.erase(it);
}

void Workbook::rebuildDependencies()
{
    m_precedents.clear();
    m_cellDependents.clear();
    m_rangeDependencies.clear();
    m_volatileCells.clear();
    for (const auto &sheetPtr : m_sheets) {
        Sheet *s = sheetPtr.get();
        for (auto it = s->cells().cbegin(); it != s->cells().cend(); ++it) {
            if (it.value().hasFormula()) {
                indexFormula(s, it.key());
            }
        }
    }
    m_dependenciesValid = true;
}

void Workbook::recalculateDirty(const QList<CellKey> &changed)
{
    QSet<CellKey> dirty;
    QList<CellKey> queue = changed;
    for (const CellKey &k : changed) {
        const Cell *cell = k.first->cell(Sheet::positionFromKey(k.second));
        if (cell && cell->hasFormula()) {
            dirty.insert(k);
        }
    }
    for (const CellKey &k : std::as_const(m_volatileCells)) {
        if (!dirty.contains(k)) {
            dirty.insert(k);
            queue.append(k);
        }
    }
    while (!queue.isEmpty()) {
        const CellKey k = queue.takeLast();
        const auto direct = m_cellDependents.constFind(k);
        if (direct != m_cellDependents.constEnd()) {
            for (const CellKey &d : direct.value()) {
                if (!dirty.contains(d)) {
                    dirty.insert(d);
                    queue.append(d);
                }
            }
        }
        const CellPosition pos = Sheet::positionFromKey(k.second);
        for (const RangeDependency &r : std::as_const(m_rangeDependencies)) {
            if (r.sheet == k.first && r.range.contains(pos) && !dirty.contains(r.formula)) {
                dirty.insert(r.formula);
                queue.append(r.formula);
            }
        }
    }

    // Mark stale, then evaluate in row-major order (dependencies resolve iteratively).
    const QSet<CellKey> edited(changed.cbegin(), changed.cend());
    QHash<Sheet *, QList<quint64>> bySheet;
    for (const CellKey &k : std::as_const(dirty)) {
        if (Cell *cell = k.first->mutableCell(Sheet::positionFromKey(k.second).row, Sheet::positionFromKey(k.second).column)) {
            cell->generation = 0;
            // Its inputs changed: a result stored in the file is now stale.
            if (cell->hasFileValue && !edited.contains(k)) {
                cell->arrayInvalidated = cell->preferFileValue;
                cell->hasFileValue = false;
                cell->preferFileValue = false;
            }
            bySheet[k.first].append(k.second);
        }
    }
    m_circular.removeIf([&dirty](const QPair<Sheet *, CellPosition> &c) {
        return dirty.contains(CellKey(c.first, Sheet::key(c.second.row, c.second.column)));
    });
    m_evaluating.clear();
    for (auto it = bySheet.begin(); it != bySheet.end(); ++it) {
        std::sort(it.value().begin(), it.value().end());
        for (quint64 k : std::as_const(it.value())) {
            const CellPosition pos = Sheet::positionFromKey(k);
            cellValue(it.key(), pos.row, pos.column);
        }
    }
    Q_EMIT recalculated();
}

void Workbook::recalculate()
{
    rebuildDependencies();
    ++m_generation;
    if (m_generation == 0) {
        m_generation = 1;
    }
    m_circular.clear();
    m_evaluating.clear();

    for (const auto &sheetPtr : m_sheets) {
        Sheet *s = sheetPtr.get();
        QList<quint64> keys;
        for (auto it = s->cells().cbegin(); it != s->cells().cend(); ++it) {
            if (it.value().hasFormula()) {
                keys.append(it.key());
            }
        }
        // Row-major order resolves typical top-to-bottom chains iteratively
        // instead of through deep recursion.
        std::sort(keys.begin(), keys.end());
        for (quint64 k : std::as_const(keys)) {
            const CellPosition pos = Sheet::positionFromKey(k);
            cellValue(s, pos.row, pos.column);
        }
    }
    Q_EMIT recalculated();
}

// ---- Undoable editing ----

void Workbook::applyCellsRaw(Sheet *sheet, const QList<CellChange> &changes)
{
    CellRange bounds;
    QList<CellKey> changed;
    changed.reserve(changes.size());
    for (const CellChange &change : changes) {
        const CellKey key(sheet, Sheet::key(change.row, change.column));
        if (m_dependenciesValid) {
            unindexFormula(key);
        }
        Cell cell = change.cell;
        cell.parsed.reset();
        cell.generation = 0;
        sheet->setCell(change.row, change.column, cell);
        if (m_dependenciesValid) {
            indexFormula(sheet, key.second);
        }
        changed.append(key);
        bounds = bounds.united(CellRange(change.row, change.column, change.row, change.column));
    }
    if (m_dependenciesValid) {
        recalculateDirty(changed);
    } else {
        recalculate();
    }
    if (bounds.isValid()) {
        Q_EMIT cellsChanged(sheet, bounds);
    }
}

void Workbook::setCells(Sheet *sheet, const QList<CellChange> &changes, const QString &actionText)
{
    if (changes.isEmpty()) {
        return;
    }
    QList<CellChange> before;
    before.reserve(changes.size());
    bool anyDifference = false;
    for (const CellChange &change : changes) {
        const Cell *old = sheet->cell(change.row, change.column);
        before.append({change.row, change.column, old ? *old : Cell()});
        anyDifference |= !(before.last().cell == change.cell);
    }
    if (!anyDifference) {
        return;
    }
    m_undoStack->push(new SetCellsCommand(this, sheet, before, changes, actionText));
}

static QString normalizeFormula(const QString &formula, const Workbook *workbook)
{
    // Like Microsoft Excel: upper-case function names and use the sheets' actual spelling.
    Formula::TokenList tokens = Formula::tokenize(formula);
    for (Formula::Token &t : tokens) {
        if (t.type == Formula::Token::Type::Function) {
            t.text = t.text.toUpper();
        } else if (t.type == Formula::Token::Type::Reference && t.hasSheet) {
            if (const Sheet *s = workbook->sheetByName(t.sheet)) {
                t.sheet = s->name();
            }
        }
    }
    return Formula::serialize(tokens);
}

void Workbook::setCellInput(Sheet *sheet, int row, int column, const QString &input)
{
    const InputParser::Result parsed = InputParser::parse(input, QLocale(), m_date1904);
    const Cell *old = sheet->cell(row, column);
    Cell cell;
    cell.styleId = old ? old->styleId : 0;
    cell.formula = parsed.formula.isEmpty() ? QString() : normalizeFormula(parsed.formula, this);
    cell.value = parsed.value;
    if (!parsed.suggestedFormat.isEmpty()) {
        const CellFormat &current = format(cell.styleId);
        if (current.numberFormat.compare(QLatin1String("General"), Qt::CaseInsensitive) == 0) {
            CellFormat f = current;
            f.numberFormat = parsed.suggestedFormat;
            cell.styleId = internFormat(f);
        }
    }
    setCells(sheet, {{row, column, cell}}, i18nc("@action undo text", "Typing \"%1\" in %2", input, CellPosition(row, column).toString()));
}

static CellRange effectiveRange(const Sheet *sheet, const CellRange &range)
{
    if (qint64(range.rowCount()) * range.columnCount() > LargeRangeThreshold) {
        return range.intersected(sheet->usedRange());
    }
    return range;
}

void Workbook::modifyFormat(Sheet *sheet, const QList<CellRange> &ranges, const std::function<void(CellFormat &)> &modifier, const QString &actionText)
{
    QList<CellChange> changes;
    QHash<int, int> styleMap; // old style → new style
    QSet<quint64> seen;
    for (const CellRange &input : ranges) {
        const CellRange range = effectiveRange(sheet, input);
        if (!range.isValid()) {
            continue;
        }
        for (int r = range.top; r <= range.bottom; ++r) {
            for (int c = range.left; c <= range.right; ++c) {
                if (seen.contains(Sheet::key(r, c))) {
                    continue;
                }
                seen.insert(Sheet::key(r, c));
                const Cell *old = sheet->cell(r, c);
                Cell cell = old ? *old : Cell();
                auto it = styleMap.constFind(cell.styleId);
                if (it == styleMap.constEnd()) {
                    CellFormat f = format(cell.styleId);
                    modifier(f);
                    it = styleMap.insert(cell.styleId, internFormat(f));
                }
                if (it.value() != cell.styleId) {
                    cell.styleId = it.value();
                    changes.append({r, c, cell});
                }
            }
        }
    }
    setCells(sheet, changes, actionText);
}

void Workbook::clearCells(Sheet *sheet, const QList<CellRange> &ranges, ClearMode mode)
{
    QList<CellChange> changes;
    for (const CellRange &input : ranges) {
        const CellRange range = input.intersected(sheet->usedRange());
        if (!range.isValid()) {
            continue;
        }
        sheet->forEachCellIn(range, [&](int r, int c, const Cell &old) {
            Cell cell = old;
            if (mode == ClearMode::All || mode == ClearMode::Contents) {
                cell.formula.clear();
                cell.value = Value();
            }
            if (mode == ClearMode::All || mode == ClearMode::Formats) {
                cell.styleId = 0;
            }
            changes.append({r, c, cell});
        });
    }
    QString text;
    switch (mode) {
    case ClearMode::All:
        text = i18nc("@action undo text", "Clear All");
        break;
    case ClearMode::Contents:
        text = i18nc("@action undo text", "Clear Contents");
        break;
    case ClearMode::Formats:
        text = i18nc("@action undo text", "Clear Formats");
        break;
    }
    setCells(sheet, changes, text);
}

Workbook::State Workbook::captureState() const
{
    State state;
    state.sheets = m_sheets;
    state.data.reserve(m_sheets.size());
    for (const auto &s : m_sheets) {
        state.data.push_back(s->data());
    }
    return state;
}

void Workbook::restoreState(const State &state)
{
    bool sheetListChanged = state.sheets.size() != m_sheets.size();
    for (size_t i = 0; !sheetListChanged && i < m_sheets.size(); ++i) {
        const SheetData &current = m_sheets[i]->data();
        const SheetData &target = state.data[i];
        sheetListChanged =
            state.sheets[i] != m_sheets[i] || current.name != target.name || current.tabColor != target.tabColor || current.hidden != target.hidden;
    }
    m_sheets = state.sheets;
    for (size_t i = 0; i < m_sheets.size(); ++i) {
        m_sheets[i]->setData(state.data[i]);
    }
    for (const auto &s : m_sheets) {
        for (auto it = s->cells().cbegin(); it != s->cells().cend(); ++it) {
            it.value().parsed.reset();
        }
    }
    recalculate();
    if (sheetListChanged) {
        Q_EMIT sheetsChanged();
    }
    for (const auto &s : m_sheets) {
        Q_EMIT sheetLayoutChanged(s.get());
    }
}

void Workbook::structuralChange(const QString &actionText, const std::function<void()> &operation)
{
    State before = captureState();
    operation();
    State after = captureState();
    m_undoStack->push(new StateCommand(this, std::move(before), after, actionText));
    // Notify as a restore would.
    for (const auto &s : m_sheets) {
        for (auto it = s->cells().cbegin(); it != s->cells().cend(); ++it) {
            it.value().parsed.reset();
        }
    }
    recalculate();
    for (const auto &s : m_sheets) {
        Q_EMIT sheetLayoutChanged(s.get());
    }
}

void Workbook::adjustFormulas(const std::function<QString(const QString &, const Sheet *)> &adjust)
{
    for (const auto &s : m_sheets) {
        QList<QPair<quint64, QString>> updates;
        for (auto it = s->cells().cbegin(); it != s->cells().cend(); ++it) {
            if (it.value().hasFormula()) {
                const QString adjusted = adjust(it.value().formula, s.get());
                if (adjusted != it.value().formula) {
                    updates.append({it.key(), adjusted});
                }
            }
        }
        for (const auto &u : std::as_const(updates)) {
            const CellPosition pos = Sheet::positionFromKey(u.first);
            Cell cell = *s->cell(pos);
            cell.formula = u.second;
            cell.parsed.reset();
            s->setCell(pos.row, pos.column, cell);
        }
    }
}

void Workbook::insertRows(Sheet *sheet, int at, int count)
{
    structuralChange(i18ncp("@action undo text", "Insert Row", "Insert %1 Rows", count), [&] {
        sheet->insertRows(at, count);
        adjustFormulas([&](const QString &f, const Sheet *fs) {
            return Formula::adjustForStructureChange(f, fs->name(), sheet->name(), Qt::Vertical, at, count);
        });
    });
}

void Workbook::removeRows(Sheet *sheet, int at, int count)
{
    structuralChange(i18ncp("@action undo text", "Delete Row", "Delete %1 Rows", count), [&] {
        sheet->removeRows(at, count);
        adjustFormulas([&](const QString &f, const Sheet *fs) {
            return Formula::adjustForStructureChange(f, fs->name(), sheet->name(), Qt::Vertical, at, -count);
        });
    });
}

void Workbook::insertColumns(Sheet *sheet, int at, int count)
{
    structuralChange(i18ncp("@action undo text", "Insert Column", "Insert %1 Columns", count), [&] {
        sheet->insertColumns(at, count);
        adjustFormulas([&](const QString &f, const Sheet *fs) {
            return Formula::adjustForStructureChange(f, fs->name(), sheet->name(), Qt::Horizontal, at, count);
        });
    });
}

void Workbook::removeColumns(Sheet *sheet, int at, int count)
{
    structuralChange(i18ncp("@action undo text", "Delete Column", "Delete %1 Columns", count), [&] {
        sheet->removeColumns(at, count);
        adjustFormulas([&](const QString &f, const Sheet *fs) {
            return Formula::adjustForStructureChange(f, fs->name(), sheet->name(), Qt::Horizontal, at, -count);
        });
    });
}

void Workbook::setColumnWidths(Sheet *sheet, const QList<int> &columns, double width)
{
    structuralChange(i18nc("@action undo text", "Column Width"), [&] {
        for (int c : columns) {
            sheet->setColumnWidth(c, width);
        }
    });
}

void Workbook::setRowHeights(Sheet *sheet, const QList<int> &rows, double height)
{
    structuralChange(i18nc("@action undo text", "Row Height"), [&] {
        for (int r : rows) {
            sheet->setRowHeight(r, height);
        }
    });
}

void Workbook::setColumnsHidden(Sheet *sheet, const QList<int> &columns, bool hidden)
{
    structuralChange(hidden ? i18nc("@action undo text", "Hide Columns") : i18nc("@action undo text", "Unhide Columns"), [&] {
        for (int c : columns) {
            sheet->setColumnHidden(c, hidden);
        }
    });
}

void Workbook::setRowsHidden(Sheet *sheet, const QList<int> &rows, bool hidden)
{
    structuralChange(hidden ? i18nc("@action undo text", "Hide Rows") : i18nc("@action undo text", "Unhide Rows"), [&] {
        for (int r : rows) {
            sheet->setRowHidden(r, hidden);
        }
    });
}

void Workbook::mergeCells(Sheet *sheet, const CellRange &range, bool center)
{
    if (!range.isValid() || range.isSingleCell()) {
        return;
    }
    structuralChange(center ? i18nc("@action undo text", "Merge & Center") : i18nc("@action undo text", "Merge Cells"), [&] {
        // Only the upper-left value is kept, as in Microsoft Excel.
        sheet->forEachCellIn(range, [&](int r, int c, const Cell &) {
            if (r == range.top && c == range.left) {
                return;
            }
            Cell cell = *sheet->cell(r, c);
            cell.formula.clear();
            cell.value = Value();
            sheet->setCell(r, c, cell);
        });
        sheet->addMerge(range);
        if (center) {
            const Cell *old = sheet->cell(range.top, range.left);
            Cell cell = old ? *old : Cell();
            CellFormat f = format(cell.styleId);
            f.horizontalAlignment = CellFormat::HorizontalAlignment::Center;
            cell.styleId = internFormat(f);
            sheet->setCell(range.top, range.left, cell);
        }
    });
}

void Workbook::unmergeCells(Sheet *sheet, const CellRange &range)
{
    structuralChange(i18nc("@action undo text", "Unmerge Cells"), [&] {
        sheet->removeMergesIn(range);
    });
}

void Workbook::sortRange(Sheet *sheet, const CellRange &range, int keyColumn, bool ascending, bool hasHeader)
{
    sortRange(sheet, range, {SortKey{keyColumn, ascending}}, hasHeader);
}

void Workbook::sortRange(Sheet *sheet, const CellRange &input, const QList<SortKey> &keys, bool hasHeader)
{
    CellRange range = effectiveRange(sheet, input);
    if (hasHeader) {
        range.top += 1;
    }
    if (!range.isValid() || range.rowCount() < 2 || keys.isEmpty()) {
        return;
    }
    structuralChange(i18nc("@action undo text", "Sort"), [&] {
        struct Row {
            int source;
            QList<Value> keys;
        };
        // Hidden rows are not moved: only the visible rows trade places.
        QList<int> slots;
        QList<Row> rows;
        for (int r = range.top; r <= range.bottom; ++r) {
            if (sheet->isRowHidden(r)) {
                continue;
            }
            Row row{r, {}};
            for (const SortKey &key : keys) {
                row.keys.append(cellValue(sheet, r, key.column));
            }
            slots.append(r);
            rows.append(row);
        }
        std::stable_sort(rows.begin(), rows.end(), [&keys](const Row &a, const Row &b) {
            for (int i = 0; i < keys.size(); ++i) {
                const Value &x = a.keys.at(i);
                const Value &y = b.keys.at(i);
                // Blank cells always sort last, as in Microsoft Excel.
                if (x.isEmpty() != y.isEmpty()) {
                    return y.isEmpty();
                }
                const int c = Formula::Evaluator::compare(x, y);
                if (c != 0) {
                    return keys.at(i).ascending ? c < 0 : c > 0;
                }
            }
            return false;
        });
        QHash<quint64, Cell> original;
        sheet->forEachCellIn(range, [&](int r, int c, const Cell &cell) {
            original.insert(Sheet::key(r, c), cell);
        });
        for (int r : std::as_const(slots)) {
            for (int c = range.left; c <= range.right; ++c) {
                sheet->removeCell(r, c);
            }
        }
        for (int i = 0; i < rows.size(); ++i) {
            const int target = slots.at(i);
            const int source = rows[i].source;
            for (int c = range.left; c <= range.right; ++c) {
                const auto it = original.constFind(Sheet::key(source, c));
                if (it == original.constEnd()) {
                    continue;
                }
                Cell cell = it.value();
                if (cell.hasFormula() && target != source) {
                    cell.formula = Formula::translate(cell.formula, target - source, 0);
                }
                sheet->setCell(target, c, cell);
            }
        }
    });
}

Workbook::ColumnKind Workbook::columnKind(Sheet *sheet, const CellRange &input)
{
    const CellRange cells = input.intersected(sheet->usedRange());
    int text = 0;
    int numbers = 0;
    int dates = 0;
    for (int r = cells.top; cells.isValid() && r <= cells.bottom; ++r) {
        for (int c = cells.left; c <= cells.right; ++c) {
            const Cell *cell = sheet->cell(r, c);
            if (!cell || !cell->hasContent()) {
                continue;
            }
            const Value value = cellValue(sheet, r, c);
            if (!value.isNumber()) {
                ++text;
            } else if (NumberFormat::isDateTime(format(cell->styleId).numberFormat)) {
                ++dates;
            } else {
                ++numbers;
            }
        }
    }
    if (dates > text && dates >= numbers) {
        return ColumnKind::Date;
    }
    return numbers > text ? ColumnKind::Number : ColumnKind::Text;
}

QString Workbook::displayText(Sheet *sheet, int row, int column)
{
    const Cell *cell = sheet->cell(row, column);
    if (!cell || !cell->hasContent()) {
        return QString();
    }
    return NumberFormat::format(cellValue(sheet, row, column), format(cell->styleId).numberFormat, QLocale(), m_date1904).text;
}

void Workbook::applyFilterRaw(Sheet *sheet)
{
    const AutoFilter &filter = sheet->autoFilter();
    if (!filter.isValid()) {
        return;
    }
    // Rows below the data are blank; they only matter (as hidden rows) while they are in use.
    const int bottom = std::min(filter.range.bottom, std::max(sheet->usedRange().bottom, filter.range.top));
    for (int r = filter.range.top + 1; r <= bottom; ++r) {
        bool visible = true;
        for (auto it = filter.columns.cbegin(); visible && it != filter.columns.cend(); ++it) {
            const int column = filter.range.left + it.key();
            visible = it.value().matches(cellValue(sheet, r, column), displayText(sheet, r, column), m_date1904);
        }
        sheet->setRowHidden(r, !visible);
    }
}

void Workbook::setAutoFilter(Sheet *sheet, const CellRange &range)
{
    const bool remove = !range.isValid();
    if (remove && !sheet->autoFilter().isValid()) {
        return;
    }
    structuralChange(i18nc("@action undo text", "Filter"), [&] {
        // Whatever the old filter hid is shown again.
        AutoFilter old = sheet->autoFilter();
        if (old.isValid()) {
            old.columns.clear();
            sheet->setAutoFilter(old);
            applyFilterRaw(sheet);
        }
        AutoFilter filter;
        filter.range = range;
        sheet->setAutoFilter(filter);
    });
}

void Workbook::setFilterColumn(Sheet *sheet, int column, const FilterColumn *columnFilter)
{
    AutoFilter filter = sheet->autoFilter();
    if (!filter.isValid() || column < filter.range.left || column > filter.range.right) {
        return;
    }
    const int id = column - filter.range.left;
    if (columnFilter) {
        filter.columns.insert(id, *columnFilter);
    } else if (!filter.columns.remove(id)) {
        return;
    }
    structuralChange(columnFilter ? i18nc("@action undo text", "Filter") : i18nc("@action undo text", "Clear Filter"), [&] {
        sheet->setAutoFilter(filter);
        applyFilterRaw(sheet);
    });
}

void Workbook::clearFilters(Sheet *sheet)
{
    AutoFilter filter = sheet->autoFilter();
    if (!filter.isFiltered()) {
        return;
    }
    filter.columns.clear();
    structuralChange(i18nc("@action undo text", "Clear Filter"), [&] {
        sheet->setAutoFilter(filter);
        applyFilterRaw(sheet);
    });
}

void Workbook::reapplyFilter(Sheet *sheet)
{
    if (!sheet->autoFilter().isFiltered()) {
        return;
    }
    structuralChange(i18nc("@action undo text", "Reapply Filter"), [&] {
        applyFilterRaw(sheet);
    });
}

QPair<int, int> Workbook::filterRecordCounts(Sheet *sheet) const
{
    const AutoFilter &filter = sheet->autoFilter();
    if (!filter.isValid()) {
        return {0, 0};
    }
    const int bottom = std::min(filter.range.bottom, sheet->usedRange().bottom);
    int total = 0;
    int shown = 0;
    for (int r = filter.range.top + 1; r <= bottom; ++r) {
        ++total;
        shown += sheet->isRowHidden(r) ? 0 : 1;
    }
    return {total, shown};
}

Sheet *Workbook::insertSheet(int index, const QString &name)
{
    Sheet *created = nullptr;
    structuralChange(i18nc("@action undo text", "Insert Sheet"), [&] {
        auto sheetPtr = std::make_shared<Sheet>(name.isEmpty() ? uniqueSheetName() : name);
        created = sheetPtr.get();
        index = std::clamp(index, 0, sheetCount());
        m_sheets.insert(m_sheets.begin() + index, sheetPtr);
    });
    Q_EMIT sheetsChanged();
    return created;
}

void Workbook::removeSheet(Sheet *sheet)
{
    const int index = indexOf(sheet);
    if (index < 0 || sheetCount() <= 1) {
        return;
    }
    const QString name = sheet->name();
    structuralChange(i18nc("@action undo text", "Delete Sheet"), [&] {
        m_sheets.erase(m_sheets.begin() + index);
        adjustFormulas([&](const QString &f, const Sheet *) {
            return Formula::invalidateSheet(f, name);
        });
    });
    Q_EMIT sheetsChanged();
}

void Workbook::renameSheet(Sheet *sheet, const QString &name)
{
    if (name == sheet->name() || !isValidSheetName(name)) {
        return;
    }
    const QString oldName = sheet->name();
    structuralChange(i18nc("@action undo text", "Rename Sheet"), [&] {
        sheet->setName(name);
        adjustFormulas([&](const QString &f, const Sheet *) {
            return Formula::renameSheet(f, oldName, name);
        });
    });
    Q_EMIT sheetsChanged();
}

void Workbook::moveSheet(Sheet *sheet, int newIndex)
{
    const int index = indexOf(sheet);
    newIndex = std::clamp(newIndex, 0, sheetCount() - 1);
    if (index < 0 || index == newIndex) {
        return;
    }
    structuralChange(i18nc("@action undo text", "Move Sheet"), [&] {
        auto ptr = m_sheets[index];
        m_sheets.erase(m_sheets.begin() + index);
        m_sheets.insert(m_sheets.begin() + newIndex, ptr);
    });
    Q_EMIT sheetsChanged();
}

void Workbook::setSheetTabColor(Sheet *sheet, const QColor &color)
{
    structuralChange(i18nc("@action undo text", "Tab Color"), [&] {
        sheet->setTabColor(color);
    });
    Q_EMIT sheetsChanged();
}

void Workbook::setSheetHidden(Sheet *sheet, bool hidden)
{
    int visible = 0;
    for (const auto &s : m_sheets) {
        visible += s->isHidden() ? 0 : 1;
    }
    if (hidden && visible <= 1) {
        return; // A workbook must keep at least one visible sheet.
    }
    structuralChange(hidden ? i18nc("@action undo text", "Hide Sheet") : i18nc("@action undo text", "Unhide Sheet"), [&] {
        sheet->setHidden(hidden);
    });
    Q_EMIT sheetsChanged();
}

void Workbook::modifySheet(Sheet *sheet, const std::function<void(Sheet *)> &modifier, const QString &actionText)
{
    structuralChange(actionText, [&] {
        modifier(sheet);
    });
}
