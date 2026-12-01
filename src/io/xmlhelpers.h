/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef XMLHELPERS_H
#define XMLHELPERS_H

#include <QColor>
#include <QString>
#include <QXmlStreamReader>

namespace XmlHelpers
{

/// Returns the attribute with the given local name, ignoring its namespace prefix.
inline QString attribute(const QXmlStreamReader &xml, QStringView localName)
{
    for (const QXmlStreamAttribute &a : xml.attributes()) {
        if (a.name() == localName) {
            return a.value().toString();
        }
    }
    return QString();
}

inline bool hasAttribute(const QXmlStreamReader &xml, QStringView localName)
{
    for (const QXmlStreamAttribute &a : xml.attributes()) {
        if (a.name() == localName) {
            return true;
        }
    }
    return false;
}

/// Parses OOXML/ODF booleans: "1", "true", "on".
inline bool toBool(const QString &value, bool fallback = false)
{
    if (value.isEmpty()) {
        return fallback;
    }
    return value == u"1" || value.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0 || value == u"on";
}

/// Parses "FFRRGGBB" or "RRGGBB".
inline QColor argbColor(const QString &value)
{
    if (value.size() == 8) {
        bool ok = false;
        const uint argb = value.toUInt(&ok, 16);
        if (ok) {
            // Microsoft Excel writes alpha 00 in many files while meaning opaque.
            return QColor::fromRgb(argb | 0xff000000);
        }
    }
    if (value.size() == 6) {
        bool ok = false;
        const uint rgb = value.toUInt(&ok, 16);
        if (ok) {
            return QColor::fromRgb(rgb | 0xff000000);
        }
    }
    return QColor();
}

/// Skips to the end of the current element.
inline void skipElement(QXmlStreamReader &xml)
{
    xml.skipCurrentElement();
}

/// Parses an ODF/CSS length ("2.258cm", "0.1in", "12pt", "16px") into points.
inline double lengthToPoints(const QString &value)
{
    static const struct {
        const char *unit;
        double factor;
    } units[] = {
        {"cm", 72.0 / 2.54},
        {"mm", 72.0 / 25.4},
        {"in", 72.0},
        {"pt", 1.0},
        {"pc", 12.0},
        {"px", 0.75},
    };
    for (const auto &u : units) {
        if (value.endsWith(QLatin1String(u.unit))) {
            return value.chopped(2).toDouble() * u.factor;
        }
    }
    return value.toDouble();
}

} // namespace XmlHelpers

#endif // XMLHELPERS_H
