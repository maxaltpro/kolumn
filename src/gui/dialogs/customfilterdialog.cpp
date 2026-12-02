/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "customfilterdialog.h"

#include "core/inputparser.h"
#include "core/numberformat.h"

#include <KLocalizedString>

#include <QComboBox>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QLabel>
#include <QRadioButton>

CustomFilterDialog::CustomFilterDialog(const QString &columnName, const QStringList &values, const QString &numberFormat, bool date1904, QWidget *parent)
    : QDialog(parent)
    , m_numberFormat(numberFormat)
    , m_date1904(date1904)
{
    setWindowTitle(i18nc("@title:window", "Custom AutoFilter"));
    auto *layout = new QGridLayout(this);
    layout->addWidget(new QLabel(i18nc("@label", "Show rows where:"), this), 0, 0, 1, 2);
    auto *name = new QLabel(columnName, this);
    QFont bold = name->font();
    bold.setBold(true);
    name->setFont(bold);
    layout->addWidget(name, 1, 0, 1, 2);

    const QList<QPair<Comparison, QString>> comparisons = {
        {None, QString()},
        {Equals, i18nc("@item:inlistbox filter comparison", "equals")},
        {DoesNotEqual, i18nc("@item:inlistbox filter comparison", "does not equal")},
        {GreaterThan, i18nc("@item:inlistbox filter comparison", "is greater than")},
        {GreaterThanOrEqual, i18nc("@item:inlistbox filter comparison", "is greater than or equal to")},
        {LessThan, i18nc("@item:inlistbox filter comparison", "is less than")},
        {LessThanOrEqual, i18nc("@item:inlistbox filter comparison", "is less than or equal to")},
        {BeginsWith, i18nc("@item:inlistbox filter comparison", "begins with")},
        {DoesNotBeginWith, i18nc("@item:inlistbox filter comparison", "does not begin with")},
        {EndsWith, i18nc("@item:inlistbox filter comparison", "ends with")},
        {DoesNotEndWith, i18nc("@item:inlistbox filter comparison", "does not end with")},
        {Contains, i18nc("@item:inlistbox filter comparison", "contains")},
        {DoesNotContain, i18nc("@item:inlistbox filter comparison", "does not contain")},
    };
    for (int i = 0; i < 2; ++i) {
        m_comparison[i] = new QComboBox(this);
        for (const auto &[comparison, text] : comparisons) {
            m_comparison[i]->addItem(text, int(comparison));
        }
        m_value[i] = new QComboBox(this);
        m_value[i]->setEditable(true);
        m_value[i]->addItem(QString());
        m_value[i]->addItems(values);
        m_value[i]->setMinimumContentsLength(24);
        m_comparison[i]->setAccessibleName(i == 0 ? i18nc("@info:whatsthis accessible name", "First comparison")
                                                  : i18nc("@info:whatsthis accessible name", "Second comparison"));
        m_value[i]->setAccessibleName(i == 0 ? i18nc("@info:whatsthis accessible name", "First value")
                                             : i18nc("@info:whatsthis accessible name", "Second value"));
        const int row = i == 0 ? 2 : 4;
        layout->addWidget(m_comparison[i], row, 0);
        layout->addWidget(m_value[i], row, 1);
    }
    m_comparison[0]->setCurrentIndex(m_comparison[0]->findData(int(Equals)));

    auto *joinRow = new QHBoxLayout;
    m_and = new QRadioButton(i18nc("@option:radio join two filter conditions", "&And"), this);
    m_or = new QRadioButton(i18nc("@option:radio join two filter conditions", "&Or"), this);
    m_and->setChecked(true);
    joinRow->addWidget(m_and);
    joinRow->addWidget(m_or);
    joinRow->addStretch(1);
    layout->addLayout(joinRow, 3, 0, 1, 2);

    auto *hint = new QLabel(i18nc("@info", "Use ? to represent any single character.\nUse * to represent any series of characters."), this);
    layout->addWidget(hint, 5, 0, 1, 2);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons, 6, 0, 1, 2);
    layout->setColumnStretch(1, 1);
    m_value[0]->setFocus();
}

QString CustomFilterDialog::displayValue(const QString &stored) const
{
    bool numeric = false;
    const double number = stored.toDouble(&numeric);
    if (!numeric) {
        return stored;
    }
    // Dates are stored as numbers; show them as the column shows them.
    if (NumberFormat::isDateTime(m_numberFormat)) {
        return NumberFormat::format(Value::number(number), m_numberFormat, QLocale(), m_date1904).text;
    }
    return QLocale().toString(number, 'g', 15);
}

void CustomFilterDialog::setFilter(const FilterColumn &filter)
{
    m_and->setChecked(filter.matchAll);
    m_or->setChecked(!filter.matchAll);
    for (int i = 0; i < 2; ++i) {
        Comparison comparison = None;
        QString value;
        if (i < filter.criteria.size()) {
            const FilterCriterion &c = filter.criteria.at(i);
            using Op = FilterCriterion::Operator;
            value = c.value;
            const bool negative = c.op == Op::NotEqual;
            bool numeric = false;
            value.toDouble(&numeric);
            if (c.op == Op::Equal || negative) {
                // "a*", "*a" and "*a*" are begins with, ends with and contains.
                const bool starts = value.size() > 1 && value.startsWith(u'*');
                const bool ends = value.size() > 1 && value.endsWith(u'*') && !value.endsWith(QLatin1String("~*"));
                const QString inner = value.mid(starts ? 1 : 0, value.size() - (starts ? 1 : 0) - (ends ? 1 : 0));
                const bool plain = !inner.contains(u'*') && !inner.contains(u'?') && !inner.isEmpty();
                if (!numeric && plain && starts && ends) {
                    comparison = negative ? DoesNotContain : Contains;
                    value = inner;
                } else if (!numeric && plain && ends) {
                    comparison = negative ? DoesNotBeginWith : BeginsWith;
                    value = inner;
                } else if (!numeric && plain && starts) {
                    comparison = negative ? DoesNotEndWith : EndsWith;
                    value = inner;
                } else {
                    comparison = negative ? DoesNotEqual : Equals;
                }
            } else {
                comparison = c.op == Op::GreaterThan ? GreaterThan
                    : c.op == Op::GreaterThanOrEqual ? GreaterThanOrEqual
                    : c.op == Op::LessThan           ? LessThan
                                                     : LessThanOrEqual;
            }
        }
        m_comparison[i]->setCurrentIndex(m_comparison[i]->findData(int(comparison)));
        m_value[i]->setEditText(displayValue(value));
    }
}

void CustomFilterDialog::setComparisons(Comparison first, Comparison second, bool matchAll)
{
    m_comparison[0]->setCurrentIndex(m_comparison[0]->findData(int(first)));
    m_comparison[1]->setCurrentIndex(m_comparison[1]->findData(int(second)));
    m_and->setChecked(matchAll);
    m_or->setChecked(!matchAll);
}

FilterCriterion CustomFilterDialog::criterion(Comparison comparison, const QString &text) const
{
    using Op = FilterCriterion::Operator;
    FilterCriterion c;
    switch (comparison) {
    case BeginsWith:
    case DoesNotBeginWith:
        c.op = comparison == BeginsWith ? Op::Equal : Op::NotEqual;
        c.value = text + u'*';
        return c;
    case EndsWith:
    case DoesNotEndWith:
        c.op = comparison == EndsWith ? Op::Equal : Op::NotEqual;
        c.value = u'*' + text;
        return c;
    case Contains:
    case DoesNotContain:
        c.op = comparison == Contains ? Op::Equal : Op::NotEqual;
        c.value = u'*' + text + u'*';
        return c;
    case DoesNotEqual:
        c.op = Op::NotEqual;
        break;
    case GreaterThan:
        c.op = Op::GreaterThan;
        break;
    case GreaterThanOrEqual:
        c.op = Op::GreaterThanOrEqual;
        break;
    case LessThan:
        c.op = Op::LessThan;
        break;
    case LessThanOrEqual:
        c.op = Op::LessThanOrEqual;
        break;
    default:
        c.op = Op::Equal;
        break;
    }
    // Numbers, dates, times and percentages compare as numbers, however they were typed.
    const InputParser::Result parsed = InputParser::parse(text, QLocale(), m_date1904);
    if (parsed.formula.isEmpty() && parsed.value.isNumber()) {
        c.value = QString::number(parsed.value.asNumber(), 'g', 15);
    } else {
        c.value = text;
    }
    return c;
}

FilterColumn CustomFilterDialog::filter() const
{
    FilterColumn column;
    column.type = FilterColumn::Type::Custom;
    column.matchAll = m_and->isChecked();
    for (int i = 0; i < 2; ++i) {
        const auto comparison = Comparison(m_comparison[i]->currentData().toInt());
        const QString text = m_value[i]->currentText();
        // "equals" nothing and "does not equal" nothing mean blanks and non-blanks.
        if (comparison == None || (text.isEmpty() && comparison != Equals && comparison != DoesNotEqual) || (text.isEmpty() && i == 1)) {
            continue;
        }
        column.criteria.append(criterion(comparison, text));
    }
    return column;
}
