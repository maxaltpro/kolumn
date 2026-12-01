/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "cellpainter.h"

#include <KColorUtils>

#include <QFontMetricsF>
#include <QPainter>

#include <cmath>

namespace CellPainter
{

namespace
{

constexpr double Padding = 2.0;
constexpr double IndentPoints = 9.0;

void drawBorder(QPainter *p, const QLineF &line, const CellBorder &border, const QColor &fallback, double scale, bool vertical)
{
    if (border.isNone()) {
        return;
    }
    QPen pen(border.color.isValid() ? border.color : fallback);
    pen.setCapStyle(Qt::SquareCap);
    double width = 1.0;
    switch (border.style) {
    case CellBorder::Style::Hair:
        pen.setStyle(Qt::DotLine);
        break;
    case CellBorder::Style::Thin:
        break;
    case CellBorder::Style::Medium:
        width = 2.0;
        break;
    case CellBorder::Style::Thick:
        width = 3.0;
        break;
    case CellBorder::Style::Dashed:
        pen.setStyle(Qt::DashLine);
        break;
    case CellBorder::Style::Dotted:
        pen.setStyle(Qt::DotLine);
        break;
    case CellBorder::Style::Double: {
        pen.setWidthF(1.0);
        p->setPen(pen);
        const QPointF offset = vertical ? QPointF(1.5, 0) : QPointF(0, 1.5);
        p->drawLine(line.translated(-offset));
        p->drawLine(line.translated(offset));
        return;
    }
    case CellBorder::Style::None:
        return;
    }
    pen.setWidthF(std::max(1.0, width * std::min(scale, 2.0) / 1.33));
    p->setPen(pen);
    p->drawLine(line);
}

} // namespace

QColor gridColor(const QPalette &palette)
{
    // Microsoft Excel's grid is a faint grey; derive it from the scheme so dark themes work.
    return KColorUtils::mix(palette.color(QPalette::Base), palette.color(QPalette::Text), 0.16);
}

QRegion repaintRegion(const QRegion &dirty, const QRect &viewport)
{
    // Wide enough for the widest border: thick, at most 4.5 px, centred on the edge.
    constexpr int Reach = 3;
    QRegion region;
    for (const QRect &rect : dirty) {
        region += rect.adjusted(-Reach, -Reach, Reach, Reach);
    }
    return region.intersected(viewport);
}

double preferredWidth(const Options &options)
{
    const QFontMetricsF fm(options.font);
    double width = 0;
    for (const QString &line : options.text.split(u'\n')) {
        width = std::max(width, fm.horizontalAdvance(line));
    }
    const int indent = options.format ? options.format->indent : 0;
    return width + 2 * Padding + 3 + indent * IndentPoints * options.scale;
}

void paint(QPainter *p, const QRectF &rect, const Options &o)
{
    static const CellFormat s_default;
    const CellFormat &f = o.format ? *o.format : s_default;

    p->save();
    if (!o.decorations) {
        // text only
    } else if (f.fillColor.isValid()) {
        p->fillRect(rect, f.fillColor);
    } else if (o.drawGridlines) {
        p->setPen(QPen(o.gridColor, 0));
        if (o.drawRightGridline) {
            p->drawLine(QPointF(rect.right(), rect.top()), QPointF(rect.right(), rect.bottom()));
        }
        p->drawLine(QPointF(rect.left(), rect.bottom()), QPointF(rect.right(), rect.bottom()));
    }

    if (!o.text.isEmpty()) {
        p->setFont(o.font);
        p->setPen(o.textColor);
        const QFontMetricsF fm(o.font);

        QRectF textRect = (o.textRect.isValid() ? o.textRect : rect).adjusted(Padding, 1, -Padding - 1, -1);
        const double indent = f.indent * IndentPoints * o.scale;

        Qt::Alignment align;
        CellFormat::HorizontalAlignment h = f.horizontalAlignment;
        if (h == CellFormat::HorizontalAlignment::General) {
            switch (o.valueType) {
            case Value::Type::Number:
                align = Qt::AlignRight;
                break;
            case Value::Type::Boolean:
            case Value::Type::Error:
                align = Qt::AlignHCenter;
                break;
            default:
                align = Qt::AlignLeft;
                break;
            }
        } else {
            switch (h) {
            case CellFormat::HorizontalAlignment::Left:
            case CellFormat::HorizontalAlignment::Fill:
                align = Qt::AlignLeft;
                break;
            case CellFormat::HorizontalAlignment::Center:
            case CellFormat::HorizontalAlignment::CenterAcrossSelection:
                align = Qt::AlignHCenter;
                break;
            case CellFormat::HorizontalAlignment::Right:
                align = Qt::AlignRight;
                break;
            case CellFormat::HorizontalAlignment::Justify:
                align = Qt::AlignJustify;
                break;
            default:
                align = Qt::AlignLeft;
                break;
            }
        }
        if (align & Qt::AlignLeft) {
            textRect.adjust(indent, 0, 0, 0);
        } else if (align & Qt::AlignRight) {
            textRect.adjust(0, 0, -indent, 0);
        }
        switch (f.verticalAlignment) {
        case CellFormat::VerticalAlignment::Top:
            align |= Qt::AlignTop;
            break;
        case CellFormat::VerticalAlignment::Center:
        case CellFormat::VerticalAlignment::Justify:
            align |= Qt::AlignVCenter;
            break;
        case CellFormat::VerticalAlignment::Bottom:
            align |= Qt::AlignBottom;
            break;
        }

        QString text = o.text;
        if (h == CellFormat::HorizontalAlignment::Fill) {
            const double w = fm.horizontalAdvance(text);
            if (w > 0) {
                const int times = std::max(1, int(textRect.width() / w));
                text = text.repeated(times);
            }
        }

        int flags = int(align);
        const bool multiLine = f.wrapText || text.contains(u'\n');
        if (multiLine) {
            flags |= Qt::TextWordWrap;
        }

        // Spilled text must join seamlessly across cells, so clip to the full cell then.
        p->setClipRect(o.textRect.isValid() ? rect : rect.adjusted(0, 0, -1, -1), Qt::IntersectClip);

        if (f.rotation != 0 && f.rotation != 255) {
            p->translate(rect.center());
            p->rotate(-f.rotation);
            const double diagonal = std::hypot(rect.width(), rect.height());
            const QRectF rotated(-diagonal / 2, -fm.height() / 2, diagonal, fm.height());
            p->drawText(rotated, int(Qt::AlignCenter), text);
        } else if (f.rotation == 255) {
            // Vertical stacked text
            QString stacked;
            for (QChar ch : text) {
                stacked += ch;
                stacked += u'\n';
            }
            p->drawText(textRect, int(Qt::AlignHCenter | Qt::AlignTop), stacked.trimmed());
        } else if (o.valueType == Value::Type::Number && !multiLine && fm.horizontalAdvance(text) > textRect.width() + 0.5) {
            // Numbers never spill into neighbours: Microsoft Excel shows "####".
            const double hashWidth = fm.horizontalAdvance(u'#');
            const int count = std::max(1, int(textRect.width() / std::max(1.0, hashWidth)));
            p->drawText(textRect, flags, QString(count, u'#'));
        } else if (f.shrinkToFit && !multiLine && fm.horizontalAdvance(text) > textRect.width()) {
            QFont shrunk = o.font;
            shrunk.setPointSizeF(o.font.pointSizeF() * textRect.width() / fm.horizontalAdvance(text));
            p->setFont(shrunk);
            p->drawText(textRect, flags, text);
        } else {
            p->drawText(textRect, flags, text);
        }
    }
    p->restore();

    if (o.decorations && f.hasBorders()) {
        p->save();
        const QColor fallback = o.automaticColor.isValid() ? o.automaticColor : QColor(Qt::black);
        drawBorder(p, QLineF(rect.topLeft(), rect.bottomLeft()), f.leftBorder, fallback, o.scale, true);
        drawBorder(p, QLineF(rect.topRight(), rect.bottomRight()), f.rightBorder, fallback, o.scale, true);
        drawBorder(p, QLineF(rect.topLeft(), rect.topRight()), f.topBorder, fallback, o.scale, false);
        drawBorder(p, QLineF(rect.bottomLeft(), rect.bottomRight()), f.bottomBorder, fallback, o.scale, false);
        p->restore();
    }
}

} // namespace CellPainter
