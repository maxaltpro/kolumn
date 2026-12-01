/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "core/inputparser.h"

#include <QTest>

class InputParserTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void parse()
    {
        const QLocale c = QLocale::c();
        QCOMPARE(InputParser::parse(QStringLiteral("=A1+1"), c).formula, QStringLiteral("A1+1"));
        QCOMPARE(InputParser::parse(QStringLiteral("42"), c).value.asNumber(), 42.0);
        QCOMPARE(InputParser::parse(QStringLiteral("'42"), c).value.asText(), QStringLiteral("42"));
        QCOMPARE(InputParser::parse(QStringLiteral("true"), c).value.type(), Value::Type::Boolean);
        QCOMPARE(InputParser::parse(QStringLiteral("#N/A"), c).value.asError(), Value::Error::NotAvailable);

        const InputParser::Result pct = InputParser::parse(QStringLiteral("15%"), c);
        QCOMPARE(pct.value.asNumber(), 0.15);
        QCOMPARE(pct.suggestedFormat, QStringLiteral("0%"));

        const InputParser::Result date = InputParser::parse(QStringLiteral("2024-01-15"), c);
        QCOMPARE(date.value.asNumber(), 45306.0);
        QCOMPARE(date.suggestedFormat, QStringLiteral("yyyy-mm-dd"));

        const InputParser::Result time = InputParser::parse(QStringLiteral("13:30"), c);
        QCOMPARE(time.value.asNumber(), 0.5625);

        QCOMPARE(InputParser::parse(QStringLiteral("hello"), c).value.asText(), QStringLiteral("hello"));
    }

    void germanLocale()
    {
        const QLocale german(QLocale::German, QLocale::Germany);
        QCOMPARE(InputParser::parse(QStringLiteral("3,5"), german).value.asNumber(), 3.5);
        const InputParser::Result grouped = InputParser::parse(QStringLiteral("1.234,5"), german);
        QCOMPARE(grouped.value.asNumber(), 1234.5);
        QCOMPARE(InputParser::parse(QStringLiteral("15.01.2024"), german).value.asNumber(), 45306.0);
    }
};

QTEST_GUILESS_MAIN(InputParserTest)
#include "inputparsertest.moc"
