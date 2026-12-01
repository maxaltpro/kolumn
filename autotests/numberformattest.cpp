/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "core/numberformat.h"

#include <QTest>

class NumberFormatTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void formats_data()
    {
        QTest::addColumn<double>("value");
        QTest::addColumn<QString>("code");
        QTest::addColumn<QString>("expected");
        QTest::newRow("general int") << 42.0 << QStringLiteral("General") << QStringLiteral("42");
        QTest::newRow("general frac") << 0.1 << QStringLiteral("General") << QStringLiteral("0.1");
        QTest::newRow("fixed") << 3.14159 << QStringLiteral("0.00") << QStringLiteral("3.14");
        QTest::newRow("thousands") << 1234567.891 << QStringLiteral("#,##0.00") << QStringLiteral("1,234,567.89");
        QTest::newRow("negative") << -1234.5 << QStringLiteral("#,##0") << QStringLiteral("-1,235");
        QTest::newRow("two sections") << -5.0 << QStringLiteral("0;(0)") << QStringLiteral("(5)");
        QTest::newRow("zero section") << 0.0 << QStringLiteral("0;-0;\"zero\"") << QStringLiteral("zero");
        QTest::newRow("percent") << 0.256 << QStringLiteral("0.0%") << QStringLiteral("25.6%");
        QTest::newRow("scientific") << 12345.0 << QStringLiteral("0.00E+00") << QStringLiteral("1.23E+04");
        QTest::newRow("small scientific") << 0.00012 << QStringLiteral("0.0E+00") << QStringLiteral("1.2E-04");
        QTest::newRow("optional decimals") << 2.5 << QStringLiteral("#.##") << QStringLiteral("2.5");
        QTest::newRow("leading zeros") << 7.0 << QStringLiteral("000") << QStringLiteral("007");
        QTest::newRow("phone") << 5551234567.0 << QStringLiteral("(000) 000-0000") << QStringLiteral("(555) 123-4567");
        QTest::newRow("currency") << 9.5 << QStringLiteral("\"$\"#,##0.00") << QStringLiteral("$9.50");
        QTest::newRow("scale thousands") << 1500000.0 << QStringLiteral("#,##0,,\"M\"") << QStringLiteral("2M");
        QTest::newRow("iso date") << 45306.0 << QStringLiteral("yyyy-mm-dd") << QStringLiteral("2024-01-15");
        QTest::newRow("us date") << 45306.0 << QStringLiteral("m/d/yyyy") << QStringLiteral("1/15/2024");
        QTest::newRow("month name") << 45306.0 << QStringLiteral("d mmmm yyyy") << QStringLiteral("15 January 2024");
        QTest::newRow("time") << 0.5625 << QStringLiteral("h:mm") << QStringLiteral("13:30");
        QTest::newRow("time ampm") << 0.5625 << QStringLiteral("h:mm AM/PM") << QStringLiteral("1:30 PM");
        QTest::newRow("elapsed") << 1.5 << QStringLiteral("[h]:mm") << QStringLiteral("36:00");
        QTest::newRow("german date") << 45306.0 << QStringLiteral("dd.mm.yyyy") << QStringLiteral("15.01.2024");
        QTest::newRow("date time") << 45306.5 << QStringLiteral("dd.mm.yyyy hh:mm") << QStringLiteral("15.01.2024 12:00");
        QTest::newRow("leap bug") << 60.0 << QStringLiteral("yyyy-mm-dd") << QStringLiteral("1900-02-29");
        QTest::newRow("fraction") << 1.25 << QStringLiteral("# ?/?") << QStringLiteral("1 1/4");
    }

    void formats()
    {
        QFETCH(double, value);
        QFETCH(QString, code);
        QFETCH(QString, expected);
        QCOMPARE(NumberFormat::format(Value::number(value), code, QLocale::c()).text, expected);
    }

    void locale()
    {
        const QLocale german(QLocale::German, QLocale::Germany);
        QCOMPARE(NumberFormat::format(Value::number(1234.5), QStringLiteral("#,##0.00"), german).text, QStringLiteral("1.234,50"));
    }

    void colors()
    {
        const NumberFormat::Result r = NumberFormat::format(Value::number(-1), QStringLiteral("0;[Red]-0"), QLocale::c());
        QCOMPARE(r.text, QStringLiteral("-1"));
        QCOMPARE(r.color, QColor(Qt::red));
    }

    void text()
    {
        QCOMPARE(NumberFormat::format(Value::text(QStringLiteral("x")), QStringLiteral("\"<\"@\">\""), QLocale::c()).text, QStringLiteral("<x>"));
    }

    void categories()
    {
        QCOMPARE(NumberFormat::category(QStringLiteral("yyyy-mm-dd")), NumberFormat::Category::Date);
        QCOMPARE(NumberFormat::category(QStringLiteral("h:mm:ss")), NumberFormat::Category::Time);
        QCOMPARE(NumberFormat::category(QStringLiteral("0.00%")), NumberFormat::Category::Percentage);
        QCOMPARE(NumberFormat::category(QStringLiteral("#,##0.00")), NumberFormat::Category::Number);
        QCOMPARE(NumberFormat::category(QStringLiteral("\"€\"#,##0.00")), NumberFormat::Category::Currency);
        QCOMPARE(NumberFormat::adjustDecimals(QStringLiteral("0.00"), 1), QStringLiteral("0.000"));
        QCOMPARE(NumberFormat::adjustDecimals(QStringLiteral("0.0"), -1), QStringLiteral("0"));
        QCOMPARE(NumberFormat::adjustDecimals(QStringLiteral("#,##0"), 1), QStringLiteral("#,##0.0"));
        QCOMPARE(NumberFormat::fromQtDateFormat(QStringLiteral("dd.MM.yyyy")), QStringLiteral("dd.mm.yyyy"));
    }
};

QTEST_GUILESS_MAIN(NumberFormatTest)
#include "numberformattest.moc"
