/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef ODSREADER_H
#define ODSREADER_H

#include "core/cellformat.h"
#include "documentio.h"
#include "package.h"

#include <QHash>
#include <QMap>

class QXmlStreamReader;
class Sheet;

/**
 * Reads OpenDocument spreadsheets (.ods).
 */
class OdsReader
{
public:
    DocumentIO::Result read(QIODevice *device, Workbook *workbook);

    /// Converts an ODF number style (as collected while reading) into an Microsoft Excel format code.
    struct NumberStyle {
        QString code; ///< Code for this style's own content.
        QList<QPair<QString, QString>> maps; ///< (condition, applied style name)
    };

private:
    using Properties = QHash<QString, QString>;

    QByteArray readPart(const QString &path) const;
    void readStyles(QXmlStreamReader &xml, bool automatic);
    void readNumberStyle(QXmlStreamReader &xml);
    void readContent();
    void readTable(QXmlStreamReader &xml);
    void readDatabaseRange(QXmlStreamReader &xml);
    void readMeta();
    void readSettings();

    Properties resolvedProperties(const QString &styleName, int depth = 0) const;
    int styleIdFor(const QString &cellStyleName);
    QString numberFormatCode(const QString &dataStyleName, int depth = 0) const;
    static QString readParagraphs(QXmlStreamReader &xml);

    mutable Package m_package;
    Workbook *m_workbook = nullptr;
    DocumentIO::Result m_result;

    QHash<QString, QString> m_fontFaces; ///< style:name → font family
    QHash<QString, Properties> m_cellStyles; ///< also holds the default style under ""
    QHash<QString, double> m_columnWidths; ///< column style → width (pt)
    QHash<QString, double> m_rowHeights; ///< row style → height (pt)
    QHash<QString, bool> m_rowOptimal;
    QHash<QString, Properties> m_tableStyles;
    QHash<QString, NumberStyle> m_numberStyles;
    QHash<QString, int> m_styleIds;
    QMap<QString, QHash<QString, QString>> m_sheetSettings; ///< sheet → config item → value
};

#endif // ODSREADER_H
