/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "clipboard.h"

#include "core/formula/tokenizer.h"
#include "core/inputparser.h"
#include "core/numberformat.h"
#include "core/workbook.h"

#include <KLocalizedString>

#include <QDataStream>
#include <QIODevice>
#include <QLocale>
#include <QMimeData>

namespace Clipboard
{

namespace
{

constexpr quint32 Magic = 0x54455353; // "TESS"
constexpr quint16 Version = 1;

void writeColor(QDataStream &s, const QColor &c)
{
    s << c.isValid() << quint32(c.isValid() ? c.rgba() : 0);
}

QColor readColor(QDataStream &s)
{
    bool valid;
    quint32 rgba;
    s >> valid >> rgba;
    return valid ? QColor::fromRgba(rgba) : QColor();
}

void writeBorder(QDataStream &s, const CellBorder &b)
{
    s << qint32(b.style);
    writeColor(s, b.color);
}

CellBorder readBorder(QDataStream &s)
{
    CellBorder b;
    qint32 style;
    s >> style;
    b.style = CellBorder::Style(style);
    b.color = readColor(s);
    return b;
}

void writeFormat(QDataStream &s, const CellFormat &f)
{
    s << f.fontFamily << f.fontSize << f.bold << f.italic << f.strikeOut << qint32(f.underline);
    writeColor(s, f.textColor);
    writeColor(s, f.fillColor);
    s << qint32(f.horizontalAlignment) << qint32(f.verticalAlignment) << f.wrapText << f.shrinkToFit << qint32(f.indent) << qint32(f.rotation);
    writeBorder(s, f.leftBorder);
    writeBorder(s, f.rightBorder);
    writeBorder(s, f.topBorder);
    writeBorder(s, f.bottomBorder);
    s << f.numberFormat << f.locked << f.hidden;
}

CellFormat readFormat(QDataStream &s)
{
    CellFormat f;
    qint32 underline, h, v, indent, rotation;
    s >> f.fontFamily >> f.fontSize >> f.bold >> f.italic >> f.strikeOut >> underline;
    f.underline = CellFormat::Underline(underline);
    f.textColor = readColor(s);
    f.fillColor = readColor(s);
    s >> h >> v >> f.wrapText >> f.shrinkToFit >> indent >> rotation;
    f.horizontalAlignment = CellFormat::HorizontalAlignment(h);
    f.verticalAlignment = CellFormat::VerticalAlignment(v);
    f.indent = indent;
    f.rotation = rotation;
    f.leftBorder = readBorder(s);
    f.rightBorder = readBorder(s);
    f.topBorder = readBorder(s);
    f.bottomBorder = readBorder(s);
    s >> f.numberFormat >> f.locked >> f.hidden;
    return f;
}

void writeValue(QDataStream &s, const Value &v)
{
    s << qint32(v.type());
    switch (v.type()) {
    case Value::Type::Number:
    case Value::Type::Boolean:
        s << v.asNumber();
        break;
    case Value::Type::Text:
        s << v.asText();
        break;
    case Value::Type::Error:
        s << qint32(v.asError());
        break;
    case Value::Type::Empty:
        break;
    }
}

Value readValue(QDataStream &s)
{
    qint32 type;
    s >> type;
    switch (Value::Type(type)) {
    case Value::Type::Number: {
        double n;
        s >> n;
        return Value::number(n);
    }
    case Value::Type::Boolean: {
        double n;
        s >> n;
        return Value::boolean(n != 0);
    }
    case Value::Type::Text: {
        QString t;
        s >> t;
        return Value::text(t);
    }
    case Value::Type::Error: {
        qint32 e;
        s >> e;
        return Value::error(Value::Error(e));
    }
    case Value::Type::Empty:
        break;
    }
    return Value();
}

QString htmlColor(const QColor &c)
{
    return c.name(QColor::HexRgb);
}

QString cssBorder(const CellBorder &b)
{
    if (b.isNone()) {
        return QString();
    }
    const char *style = "solid";
    int width = 1;
    switch (b.style) {
    case CellBorder::Style::Medium:
        width = 2;
        break;
    case CellBorder::Style::Thick:
        width = 3;
        break;
    case CellBorder::Style::Dashed:
        style = "dashed";
        break;
    case CellBorder::Style::Dotted:
    case CellBorder::Style::Hair:
        style = "dotted";
        break;
    case CellBorder::Style::Double:
        style = "double";
        width = 3;
        break;
    default:
        break;
    }
    return QStringLiteral("%1px %2 %3").arg(width).arg(QLatin1String(style), b.color.isValid() ? htmlColor(b.color) : QStringLiteral("#000000"));
}

struct ClipCell {
    int row;
    int column;
    QString formula;
    Value value;
    CellFormat format;
};

} // namespace

QMimeData *copy(Workbook *workbook, Sheet *sheet, const CellRange &input)
{
    const CellRange used = sheet->usedRange();
    // Whole rows/columns: limit to the used area.
    CellRange range = input;
    if (qint64(range.rowCount()) * range.columnCount() > 1000000) {
        range = input.intersected(used);
        if (!range.isValid()) {
            range = CellRange(input.topLeft());
        }
    }

    auto *mime = new QMimeData;
    QByteArray native;
    QDataStream stream(&native, QIODevice::WriteOnly);
    stream << Magic << Version << sheet->name() << range.top << range.left << range.rowCount() << range.columnCount();

    QList<ClipCell> cells;
    sheet->forEachCellIn(range, [&](int r, int c, const Cell &cell) {
        cells.append({r - range.top, c - range.left, cell.formula, cell.value, workbook->format(cell.styleId)});
    });
    stream << qint32(cells.size());
    for (const ClipCell &c : std::as_const(cells)) {
        stream << qint32(c.row) << qint32(c.column) << c.formula;
        writeValue(stream, c.value);
        writeFormat(stream, c.format);
    }
    mime->setData(QString::fromLatin1(MimeType), native);

    // Plain text (tab-separated, displayed values) and HTML.
    const QLocale locale;
    QString text;
    QString html = QStringLiteral("<html><head><meta charset=\"utf-8\"></head><body><table style=\"border-collapse:collapse\">");
    for (int r = range.top; r <= range.bottom; ++r) {
        QStringList row;
        html += QStringLiteral("<tr>");
        for (int c = range.left; c <= range.right; ++c) {
            const Cell *cell = sheet->cell(r, c);
            const CellFormat &f = workbook->format(cell ? cell->styleId : 0);
            const QString shown = cell ? NumberFormat::format(workbook->cellValue(sheet, r, c), f.numberFormat, locale, workbook->date1904()).text : QString();
            row.append(shown.contains(u'\t') || shown.contains(u'\n') ? u'"' + QString(shown).replace(u'"', QStringLiteral("\"\"")) + u'"' : shown);

            QStringList css;
            if (f.bold) {
                css << QStringLiteral("font-weight:bold");
            }
            if (f.italic) {
                css << QStringLiteral("font-style:italic");
            }
            if (f.underline != CellFormat::Underline::None) {
                css << QStringLiteral("text-decoration:underline");
            }
            if (!f.fontFamily.isEmpty()) {
                css << QStringLiteral("font-family:'%1'").arg(f.fontFamily);
            }
            if (f.fontSize > 0) {
                css << QStringLiteral("font-size:%1pt").arg(f.fontSize);
            }
            if (f.textColor.isValid()) {
                css << QStringLiteral("color:%1").arg(htmlColor(f.textColor));
            }
            if (f.fillColor.isValid()) {
                css << QStringLiteral("background:%1").arg(htmlColor(f.fillColor));
            }
            const QString borders[] = {cssBorder(f.leftBorder), cssBorder(f.rightBorder), cssBorder(f.topBorder), cssBorder(f.bottomBorder)};
            const char *sides[] = {"left", "right", "top", "bottom"};
            for (int i = 0; i < 4; ++i) {
                if (!borders[i].isEmpty()) {
                    css << QStringLiteral("border-%1:%2").arg(QLatin1String(sides[i]), borders[i]);
                }
            }
            if (cell && cell->value.isNumber() && f.horizontalAlignment == CellFormat::HorizontalAlignment::General) {
                css << QStringLiteral("text-align:right");
            }
            html += QStringLiteral("<td style=\"%1\">%2</td>").arg(css.join(u';'), shown.toHtmlEscaped().replace(u'\n', QStringLiteral("<br>")));
        }
        html += QStringLiteral("</tr>");
        text += row.join(u'\t') + u'\n';
    }
    html += QStringLiteral("</table></body></html>");
    mime->setText(text);
    mime->setHtml(html);
    return mime;
}

CellRange paste(Workbook *workbook,
                Sheet *sheet,
                const CellPosition &target,
                const QMimeData *mime,
                PasteMode mode,
                bool transpose,
                Sheet *cutSheet,
                const CellRange &cutSource)
{
    QList<Workbook::CellChange> changes;
    QHash<quint64, int> changeIndex;
    auto put = [&](int row, int column, const Cell &cell) {
        if (row < 0 || column < 0 || row >= SheetLimits::MaxRows || column >= SheetLimits::MaxColumns) {
            return;
        }
        const quint64 key = Sheet::key(row, column);
        const auto it = changeIndex.constFind(key);
        if (it != changeIndex.constEnd()) {
            changes[it.value()].cell = cell;
        } else {
            changeIndex.insert(key, int(changes.size()));
            changes.append({row, column, cell});
        }
    };

    const QByteArray native = mime->data(QString::fromLatin1(MimeType));
    if (!native.isEmpty()) {
        QDataStream stream(native);
        quint32 magic;
        quint16 version;
        QString sourceSheet;
        int top, left, rows, columns;
        stream >> magic >> version >> sourceSheet >> top >> left >> rows >> columns;
        if (magic != Magic || version != Version) {
            return CellRange();
        }
        qint32 count;
        stream >> count;
        QHash<quint64, ClipCell> clip;
        for (qint32 i = 0; i < count && !stream.atEnd(); ++i) {
            ClipCell c;
            qint32 r, col;
            stream >> r >> col >> c.formula;
            c.row = r;
            c.column = col;
            c.value = readValue(stream);
            c.format = readFormat(stream);
            clip.insert(Sheet::key(c.row, c.column), c);
        }

        const bool isCut = cutSheet && cutSource.isValid();
        // Cut: clear the source first so overlapping moves work.
        if (isCut) {
            for (int r = cutSource.top; r <= cutSource.bottom; ++r) {
                for (int c = cutSource.left; c <= cutSource.right; ++c) {
                    if (cutSheet == sheet) {
                        put(r, c, Cell());
                    }
                }
            }
        }

        const int outRows = transpose ? columns : rows;
        const int outColumns = transpose ? rows : columns;
        for (int r = 0; r < rows; ++r) {
            for (int c = 0; c < columns; ++c) {
                const int tr = target.row + (transpose ? c : r);
                const int tc = target.column + (transpose ? r : c);
                const Cell *existing = sheet->cell(tr, tc);
                Cell cell = (existing && !(isCut && cutSheet == sheet && cutSource.contains(tr, tc))) ? *existing : Cell();
                const auto it = clip.constFind(Sheet::key(r, c));
                const bool hasSource = it != clip.constEnd();
                const ClipCell source = hasSource ? it.value() : ClipCell{r, c, QString(), Value(), CellFormat()};

                if (mode == PasteMode::All || mode == PasteMode::AllExceptBorders || mode == PasteMode::Formulas || mode == PasteMode::Values) {
                    if (mode == PasteMode::Values) {
                        cell.formula.clear();
                        cell.value = source.value;
                    } else {
                        cell.value = source.value;
                        cell.formula = source.formula;
                        if (!cell.formula.isEmpty() && !isCut) {
                            // Relative references move with the paste, as in Microsoft Excel.
                            cell.formula = Formula::translate(cell.formula, tr - (top + r), tc - (left + c));
                        }
                    }
                }
                if (mode == PasteMode::All || mode == PasteMode::Formats || mode == PasteMode::AllExceptBorders) {
                    CellFormat f = source.format;
                    if (mode == PasteMode::AllExceptBorders) {
                        const CellFormat &current = workbook->format(cell.styleId);
                        f.leftBorder = current.leftBorder;
                        f.rightBorder = current.rightBorder;
                        f.topBorder = current.topBorder;
                        f.bottomBorder = current.bottomBorder;
                    }
                    cell.styleId = workbook->internFormat(f);
                }
                put(tr, tc, cell);
            }
        }
        workbook->setCells(sheet, changes, isCut ? i18nc("@action undo text", "Move") : i18nc("@action undo text", "Paste"));
        return CellRange(target.row, target.column, target.row + outRows - 1, target.column + outColumns - 1);
    }

    // Plain text from other applications: tab-separated rows.
    QString text = mime->text();
    if (text.isEmpty()) {
        return CellRange();
    }
    if (text.endsWith(u'\n')) {
        text.chop(1);
    }
    const QStringList lines = text.split(u'\n');
    int maxColumns = 0;
    for (int r = 0; r < lines.size(); ++r) {
        QString line = lines[r];
        if (line.endsWith(u'\r')) {
            line.chop(1);
        }
        const QStringList fields = line.split(u'\t');
        maxColumns = std::max(maxColumns, int(fields.size()));
        for (int c = 0; c < fields.size(); ++c) {
            const int tr = target.row + (transpose ? c : r);
            const int tc = target.column + (transpose ? r : c);
            QString field = fields[c];
            if (field.size() >= 2 && field.startsWith(u'"') && field.endsWith(u'"')) {
                field = field.mid(1, field.size() - 2).replace(QStringLiteral("\"\""), QStringLiteral("\""));
            }
            const InputParser::Result parsed = InputParser::parse(field, QLocale(), workbook->date1904());
            const Cell *existing = sheet->cell(tr, tc);
            Cell cell;
            cell.formula = parsed.formula;
            cell.value = parsed.value;
            cell.styleId = existing ? existing->styleId : 0;
            if (!parsed.suggestedFormat.isEmpty() && workbook->format(cell.styleId).numberFormat == u"General") {
                CellFormat f = workbook->format(cell.styleId);
                f.numberFormat = parsed.suggestedFormat;
                cell.styleId = workbook->internFormat(f);
            }
            put(tr, tc, cell);
        }
    }
    workbook->setCells(sheet, changes, i18nc("@action undo text", "Paste"));
    const int rows = int(lines.size());
    return transpose ? CellRange(target.row, target.column, target.row + maxColumns - 1, target.column + rows - 1)
                     : CellRange(target.row, target.column, target.row + rows - 1, target.column + maxColumns - 1);
}

} // namespace Clipboard
