/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "formatcellsdialog.h"

#include "core/numberformat.h"

#include <KColorButton>
#include <KFontChooser>
#include <KLocalizedString>

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

namespace
{
enum Category {
    General,
    Number,
    Currency,
    Accounting,
    Date,
    Time,
    Percentage,
    Fraction,
    Scientific,
    Text,
    Custom,
};
}

FormatCellsDialog::FormatCellsDialog(const CellFormat &format, const Value &sample, const QFont &defaultFont, bool date1904, QWidget *parent)
    : KPageDialog(parent)
    , m_initial(format)
    , m_sample(sample)
    , m_defaultFont(defaultFont)
    , m_date1904(date1904)
{
    setWindowTitle(i18nc("@title:window", "Format Cells"));
    setFaceType(KPageDialog::Tabbed);
    setStandardButtons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);

    m_pages.append(addPage(createNumberPage(), i18nc("@title:tab", "Number")));
    m_pages.append(addPage(createAlignmentPage(), i18nc("@title:tab", "Alignment")));
    m_pages.append(addPage(createFontPage(), i18nc("@title:tab", "Font")));
    m_pages.append(addPage(createBorderPage(), i18nc("@title:tab", "Border")));
    m_pages.append(addPage(createFillPage(), i18nc("@title:tab", "Fill")));
    m_pages.append(addPage(createProtectionPage(), i18nc("@title:tab", "Protection")));
    updateNumberOptions();
    updateSample();
}

void FormatCellsDialog::setCurrentPage(Page page)
{
    KPageDialog::setCurrentPage(m_pages.value(int(page)));
}

QWidget *FormatCellsDialog::createNumberPage()
{
    auto *page = new QWidget;
    auto *layout = new QHBoxLayout(page);

    auto *left = new QVBoxLayout;
    left->addWidget(new QLabel(i18nc("@label", "Category:"), page));
    m_categories = new QListWidget(page);
    m_categories->addItems({
        i18nc("@item number format category", "General"),
        i18nc("@item number format category", "Number"),
        i18nc("@item number format category", "Currency"),
        i18nc("@item number format category", "Accounting"),
        i18nc("@item number format category", "Date"),
        i18nc("@item number format category", "Time"),
        i18nc("@item number format category", "Percentage"),
        i18nc("@item number format category", "Fraction"),
        i18nc("@item number format category", "Scientific"),
        i18nc("@item number format category", "Text"),
        i18nc("@item number format category", "Custom"),
    });
    m_categories->setMaximumWidth(160);
    left->addWidget(m_categories);
    layout->addLayout(left);

    auto *right = new QVBoxLayout;
    auto *sampleBox = new QGroupBox(i18nc("@title:group", "Sample"), page);
    auto *sampleLayout = new QVBoxLayout(sampleBox);
    m_sampleLabel = new QLabel(sampleBox);
    sampleLayout->addWidget(m_sampleLabel);
    right->addWidget(sampleBox);

    auto *form = new QFormLayout;
    m_decimals = new QSpinBox(page);
    m_decimals->setRange(0, 30);
    m_decimals->setValue(2);
    form->addRow(i18nc("@label:spinbox", "Decimal places:"), m_decimals);
    m_thousands = new QCheckBox(i18nc("@option:check", "Use 1000 separator (%1)", QLocale().groupSeparator()), page);
    form->addRow(QString(), m_thousands);
    right->addLayout(form);

    m_typeList = new QListWidget(page);
    right->addWidget(new QLabel(i18nc("@label", "Type:"), page));
    right->addWidget(m_typeList, 1);
    m_customCode = new QLineEdit(page);
    m_customCode->setPlaceholderText(i18nc("@info:placeholder", "Format code, e.g. #,##0.00"));
    right->addWidget(m_customCode);
    layout->addLayout(right, 1);

    // Select the initial category.
    const QString code = m_initial.numberFormat;
    int category = Custom;
    switch (NumberFormat::category(code)) {
    case NumberFormat::Category::General:
        category = General;
        break;
    case NumberFormat::Category::Number:
        category = Number;
        break;
    case NumberFormat::Category::Currency:
        category = Currency;
        break;
    case NumberFormat::Category::Accounting:
        category = Accounting;
        break;
    case NumberFormat::Category::Date:
        category = Date;
        break;
    case NumberFormat::Category::Time:
        category = Time;
        break;
    case NumberFormat::Category::Percentage:
        category = Percentage;
        break;
    case NumberFormat::Category::Fraction:
        category = Fraction;
        break;
    case NumberFormat::Category::Scientific:
        category = Scientific;
        break;
    case NumberFormat::Category::Text:
        category = Text;
        break;
    case NumberFormat::Category::Custom:
        category = Custom;
        break;
    }
    const int decimals = NumberFormat::decimalPlaces(code);
    if (decimals >= 0) {
        m_decimals->setValue(decimals);
    }
    m_thousands->setChecked(code.contains(u','));
    m_customCode->setText(code);
    m_categories->setCurrentRow(category);

    connect(m_categories, &QListWidget::currentRowChanged, this, [this] {
        updateNumberOptions();
        updateSample();
    });
    connect(m_decimals, &QSpinBox::valueChanged, this, &FormatCellsDialog::updateSample);
    connect(m_thousands, &QCheckBox::toggled, this, &FormatCellsDialog::updateSample);
    connect(m_typeList, &QListWidget::currentRowChanged, this, &FormatCellsDialog::updateSample);
    connect(m_customCode, &QLineEdit::textEdited, this, &FormatCellsDialog::updateSample);
    return page;
}

void FormatCellsDialog::updateNumberOptions()
{
    const int category = m_categories->currentRow();
    const bool decimals = category == Number || category == Currency || category == Accounting || category == Percentage || category == Scientific;
    m_decimals->setEnabled(decimals);
    m_thousands->setVisible(category == Number);
    m_customCode->setVisible(category == Custom);

    m_typeList->clear();
    const QLocale locale;
    if (category == Date) {
        const QStringList codes = {NumberFormat::shortDateCode(locale),
                                   NumberFormat::longDateCode(locale),
                                   QStringLiteral("yyyy-mm-dd"),
                                   QStringLiteral("d-mmm-yy"),
                                   QStringLiteral("d-mmm"),
                                   QStringLiteral("mmm-yy"),
                                   QStringLiteral("mmmm d, yyyy"),
                                   NumberFormat::shortDateCode(locale) + QStringLiteral(" h:mm")};
        const Value sample = Value::number(45678.5);
        for (const QString &code : codes) {
            auto *item = new QListWidgetItem(NumberFormat::format(sample, code, locale).text, m_typeList);
            item->setData(Qt::UserRole, code);
        }
    } else if (category == Time) {
        const QStringList codes = {NumberFormat::timeCode(locale),
                                   QStringLiteral("h:mm"),
                                   QStringLiteral("h:mm:ss"),
                                   QStringLiteral("h:mm AM/PM"),
                                   QStringLiteral("h:mm:ss AM/PM"),
                                   QStringLiteral("[h]:mm:ss"),
                                   QStringLiteral("mm:ss.0")};
        const Value sample = Value::number(1.5625);
        for (const QString &code : codes) {
            auto *item = new QListWidgetItem(NumberFormat::format(sample, code, locale).text + QStringLiteral("  (") + code + u')', m_typeList);
            item->setData(Qt::UserRole, code);
        }
    } else if (category == Fraction) {
        const QStringList codes = {QStringLiteral("# ?/?"),
                                   QStringLiteral("# ??/??"),
                                   QStringLiteral("# ???/???"),
                                   QStringLiteral("# ?/2"),
                                   QStringLiteral("# ?/4"),
                                   QStringLiteral("# ?/8"),
                                   QStringLiteral("# ??/16")};
        for (const QString &code : codes) {
            auto *item = new QListWidgetItem(code, m_typeList);
            item->setData(Qt::UserRole, code);
        }
    } else if (category == Custom) {
        const QStringList codes = {QStringLiteral("General"),
                                   QStringLiteral("0"),
                                   QStringLiteral("0.00"),
                                   QStringLiteral("#,##0"),
                                   QStringLiteral("#,##0.00"),
                                   QStringLiteral("#,##0;[Red]-#,##0"),
                                   QStringLiteral("0%"),
                                   QStringLiteral("0.00E+00"),
                                   QStringLiteral("@"),
                                   QStringLiteral("yyyy-mm-dd hh:mm:ss")};
        for (const QString &code : codes) {
            auto *item = new QListWidgetItem(code, m_typeList);
            item->setData(Qt::UserRole, code);
        }
        connect(m_typeList, &QListWidget::itemClicked, m_customCode, [this](QListWidgetItem *item) {
            m_customCode->setText(item->data(Qt::UserRole).toString());
            updateSample();
        });
    }
    m_typeList->setVisible(m_typeList->count() > 0);
    if (m_typeList->count() > 0) {
        m_typeList->setCurrentRow(0);
        for (int i = 0; i < m_typeList->count(); ++i) {
            if (m_typeList->item(i)->data(Qt::UserRole).toString() == m_initial.numberFormat) {
                m_typeList->setCurrentRow(i);
            }
        }
    }
}

QString FormatCellsDialog::currentNumberCode() const
{
    const QLocale locale;
    const int decimals = m_decimals->value();
    switch (m_categories->currentRow()) {
    case General:
        return QStringLiteral("General");
    case Number:
        return NumberFormat::numberCode(decimals, m_thousands->isChecked());
    case Currency:
        return NumberFormat::currencyCode(locale, decimals);
    case Accounting:
        return NumberFormat::accountingCode(locale, decimals);
    case Percentage:
        return NumberFormat::percentCode(decimals);
    case Scientific:
        return NumberFormat::scientificCode(decimals);
    case Text:
        return NumberFormat::textCode();
    case Date:
    case Time:
    case Fraction:
        return m_typeList->currentItem() ? m_typeList->currentItem()->data(Qt::UserRole).toString() : m_initial.numberFormat;
    case Custom:
    default:
        return m_customCode->text().isEmpty() ? QStringLiteral("General") : m_customCode->text();
    }
}

void FormatCellsDialog::updateSample()
{
    if (!m_sampleLabel) {
        return;
    }
    const Value sample = m_sample.isEmpty() ? Value::number(1234.5678) : m_sample;
    m_sampleLabel->setText(NumberFormat::format(sample, currentNumberCode(), QLocale(), m_date1904).text);
}

QWidget *FormatCellsDialog::createAlignmentPage()
{
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);

    auto *textAlign = new QGroupBox(i18nc("@title:group", "Text alignment"), page);
    auto *form = new QFormLayout(textAlign);
    m_horizontal = new QComboBox(textAlign);
    m_horizontal->addItems({i18nc("@item horizontal alignment", "General"),
                            i18nc("@item horizontal alignment", "Left (Indent)"),
                            i18nc("@item horizontal alignment", "Center"),
                            i18nc("@item horizontal alignment", "Right (Indent)"),
                            i18nc("@item horizontal alignment", "Fill"),
                            i18nc("@item horizontal alignment", "Justify"),
                            i18nc("@item horizontal alignment", "Center Across Selection")});
    m_horizontal->setCurrentIndex(int(m_initial.horizontalAlignment));
    form->addRow(i18nc("@label:listbox", "Horizontal:"), m_horizontal);
    m_indent = new QSpinBox(textAlign);
    m_indent->setRange(0, 15);
    m_indent->setValue(m_initial.indent);
    form->addRow(i18nc("@label:spinbox", "Indent:"), m_indent);
    m_vertical = new QComboBox(textAlign);
    m_vertical->addItems({i18nc("@item vertical alignment", "Bottom"),
                          i18nc("@item vertical alignment", "Center"),
                          i18nc("@item vertical alignment", "Top"),
                          i18nc("@item vertical alignment", "Justify")});
    m_vertical->setCurrentIndex(int(m_initial.verticalAlignment));
    form->addRow(i18nc("@label:listbox", "Vertical:"), m_vertical);
    layout->addWidget(textAlign);

    auto *control = new QGroupBox(i18nc("@title:group", "Text control"), page);
    auto *controlLayout = new QVBoxLayout(control);
    m_wrap = new QCheckBox(i18nc("@option:check", "Wrap text"), control);
    m_wrap->setChecked(m_initial.wrapText);
    m_shrink = new QCheckBox(i18nc("@option:check", "Shrink to fit"), control);
    m_shrink->setChecked(m_initial.shrinkToFit);
    m_merge = new QCheckBox(i18nc("@option:check", "Merge cells"), control);
    controlLayout->addWidget(m_wrap);
    controlLayout->addWidget(m_shrink);
    controlLayout->addWidget(m_merge);
    layout->addWidget(control);

    auto *orientation = new QGroupBox(i18nc("@title:group", "Orientation"), page);
    auto *orientationLayout = new QFormLayout(orientation);
    m_rotation = new QSpinBox(orientation);
    m_rotation->setRange(-90, 90);
    m_rotation->setSuffix(i18nc("@item:valuesuffix degrees", "°"));
    m_rotation->setValue(m_initial.rotation == 255 ? 0 : m_initial.rotation);
    orientationLayout->addRow(i18nc("@label:spinbox", "Degrees:"), m_rotation);
    layout->addWidget(orientation);
    layout->addStretch(1);
    return page;
}

QWidget *FormatCellsDialog::createFontPage()
{
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    m_fontChooser = new KFontChooser(KFontChooser::NoDisplayFlags, page);
    QFont font = m_defaultFont;
    if (!m_initial.fontFamily.isEmpty()) {
        font.setFamily(m_initial.fontFamily);
    }
    if (m_initial.fontSize > 0) {
        font.setPointSizeF(m_initial.fontSize);
    }
    font.setBold(m_initial.bold);
    font.setItalic(m_initial.italic);
    m_fontChooser->setFont(font);
    layout->addWidget(m_fontChooser, 1);

    auto *form = new QFormLayout;
    m_underline = new QComboBox(page);
    m_underline->addItems({i18nc("@item underline", "None"), i18nc("@item underline", "Single"), i18nc("@item underline", "Double")});
    m_underline->setCurrentIndex(int(m_initial.underline));
    form->addRow(i18nc("@label:listbox", "Underline:"), m_underline);

    auto *colorRow = new QHBoxLayout;
    m_automaticColor = new QCheckBox(i18nc("@option:check font colour", "Automatic"), page);
    m_automaticColor->setChecked(!m_initial.textColor.isValid());
    m_fontColor = new KColorButton(m_initial.textColor.isValid() ? m_initial.textColor : QColor(Qt::black), page);
    m_fontColor->setEnabled(m_initial.textColor.isValid());
    connect(m_automaticColor, &QCheckBox::toggled, m_fontColor, [this](bool automatic) {
        m_fontColor->setEnabled(!automatic);
    });
    colorRow->addWidget(m_automaticColor);
    colorRow->addWidget(m_fontColor);
    colorRow->addStretch(1);
    form->addRow(i18nc("@label", "Color:"), colorRow);

    m_strike = new QCheckBox(i18nc("@option:check", "Strikethrough"), page);
    m_strike->setChecked(m_initial.strikeOut);
    form->addRow(i18nc("@label", "Effects:"), m_strike);
    layout->addLayout(form);
    return page;
}

QWidget *FormatCellsDialog::createBorderPage()
{
    auto *page = new QWidget;
    auto *layout = new QHBoxLayout(page);

    auto *presets = new QGroupBox(i18nc("@title:group", "Presets"), page);
    auto *presetLayout = new QVBoxLayout(presets);
    auto *none = new QPushButton(QIcon::fromTheme(QStringLiteral("format-border-set-none")), i18nc("@action:button border preset", "None"), presets);
    auto *outline = new QPushButton(QIcon::fromTheme(QStringLiteral("format-border-set-external")), i18nc("@action:button border preset", "Outline"), presets);
    auto *inside = new QPushButton(QIcon::fromTheme(QStringLiteral("format-border-set-internal")), i18nc("@action:button border preset", "Inside"), presets);
    presetLayout->addWidget(none);
    presetLayout->addWidget(outline);
    presetLayout->addWidget(inside);
    presetLayout->addStretch(1);
    layout->addWidget(presets);

    auto *edges = new QGroupBox(i18nc("@title:group", "Border"), page);
    auto *edgeLayout = new QVBoxLayout(edges);
    m_borderTop = new QCheckBox(i18nc("@option:check border edge", "Top"), edges);
    m_borderBottom = new QCheckBox(i18nc("@option:check border edge", "Bottom"), edges);
    m_borderLeft = new QCheckBox(i18nc("@option:check border edge", "Left"), edges);
    m_borderRight = new QCheckBox(i18nc("@option:check border edge", "Right"), edges);
    m_borderInsideH = new QCheckBox(i18nc("@option:check border edge", "Inside horizontal"), edges);
    m_borderInsideV = new QCheckBox(i18nc("@option:check border edge", "Inside vertical"), edges);
    m_borderTop->setChecked(!m_initial.topBorder.isNone());
    m_borderBottom->setChecked(!m_initial.bottomBorder.isNone());
    m_borderLeft->setChecked(!m_initial.leftBorder.isNone());
    m_borderRight->setChecked(!m_initial.rightBorder.isNone());
    for (QCheckBox *box : {m_borderTop, m_borderBottom, m_borderLeft, m_borderRight, m_borderInsideH, m_borderInsideV}) {
        edgeLayout->addWidget(box);
        connect(box, &QCheckBox::toggled, this, [this] {
            m_bordersTouched = true;
        });
    }
    edgeLayout->addStretch(1);
    layout->addWidget(edges);

    auto *line = new QGroupBox(i18nc("@title:group", "Line"), page);
    auto *lineLayout = new QFormLayout(line);
    m_borderStyle = new QComboBox(line);
    m_borderStyle->addItems({i18nc("@item border style", "Thin"),
                             i18nc("@item border style", "Medium"),
                             i18nc("@item border style", "Thick"),
                             i18nc("@item border style", "Dashed"),
                             i18nc("@item border style", "Dotted"),
                             i18nc("@item border style", "Double"),
                             i18nc("@item border style", "Hair")});
    m_borderColor = new KColorButton(Qt::black, line);
    lineLayout->addRow(i18nc("@label:listbox", "Style:"), m_borderStyle);
    lineLayout->addRow(i18nc("@label", "Color:"), m_borderColor);
    connect(m_borderStyle, &QComboBox::currentIndexChanged, this, [this] {
        m_bordersTouched = true;
    });
    connect(m_borderColor, &KColorButton::changed, this, [this] {
        m_bordersTouched = true;
    });
    layout->addWidget(line);

    connect(none, &QPushButton::clicked, this, [this] {
        for (QCheckBox *box : {m_borderTop, m_borderBottom, m_borderLeft, m_borderRight, m_borderInsideH, m_borderInsideV}) {
            box->setChecked(false);
        }
        m_bordersTouched = true;
    });
    connect(outline, &QPushButton::clicked, this, [this] {
        for (QCheckBox *box : {m_borderTop, m_borderBottom, m_borderLeft, m_borderRight}) {
            box->setChecked(true);
        }
    });
    connect(inside, &QPushButton::clicked, this, [this] {
        m_borderInsideH->setChecked(true);
        m_borderInsideV->setChecked(true);
    });
    return page;
}

QWidget *FormatCellsDialog::createFillPage()
{
    auto *page = new QWidget;
    auto *layout = new QFormLayout(page);
    m_noFill = new QCheckBox(i18nc("@option:check", "No Color"), page);
    m_noFill->setChecked(!m_initial.fillColor.isValid());
    m_fillColor = new KColorButton(m_initial.fillColor.isValid() ? m_initial.fillColor : QColor(Qt::yellow), page);
    m_fillColor->setEnabled(m_initial.fillColor.isValid());
    connect(m_noFill, &QCheckBox::toggled, m_fillColor, [this](bool none) {
        m_fillColor->setEnabled(!none);
    });
    layout->addRow(i18nc("@label", "Background color:"), m_noFill);
    layout->addRow(QString(), m_fillColor);
    return page;
}

QWidget *FormatCellsDialog::createProtectionPage()
{
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    m_locked = new QCheckBox(i18nc("@option:check", "Locked"), page);
    m_locked->setChecked(m_initial.locked);
    m_hidden = new QCheckBox(i18nc("@option:check", "Hidden"), page);
    m_hidden->setChecked(m_initial.hidden);
    layout->addWidget(m_locked);
    layout->addWidget(m_hidden);
    auto *note =
        new QLabel(i18nc("@info", "Locking cells or hiding formulas has no effect until you protect the worksheet (Review tab, Protect Sheet button)."), page);
    note->setWordWrap(true);
    layout->addWidget(note);
    layout->addStretch(1);
    return page;
}

CellFormat FormatCellsDialog::format() const
{
    CellFormat f = m_initial;
    f.numberFormat = currentNumberCode();

    f.horizontalAlignment = CellFormat::HorizontalAlignment(m_horizontal->currentIndex());
    f.verticalAlignment = CellFormat::VerticalAlignment(m_vertical->currentIndex());
    f.indent = m_indent->value();
    f.rotation = m_rotation->value();
    f.wrapText = m_wrap->isChecked();
    f.shrinkToFit = m_shrink->isChecked();

    const QFont font = m_fontChooser->font();
    if (font.family() != m_defaultFont.family() || !m_initial.fontFamily.isEmpty()) {
        f.fontFamily = font.family() == m_defaultFont.family() && m_initial.fontFamily.isEmpty() ? QString() : font.family();
    }
    const bool sizeChanged = std::abs(font.pointSizeF() - (m_initial.fontSize > 0 ? m_initial.fontSize : m_defaultFont.pointSizeF())) > 0.01;
    if (sizeChanged) {
        f.fontSize = font.pointSizeF();
    }
    f.bold = font.bold();
    f.italic = font.italic();
    f.underline = CellFormat::Underline(m_underline->currentIndex());
    f.textColor = m_automaticColor->isChecked() ? QColor() : m_fontColor->color();
    f.strikeOut = m_strike->isChecked();

    f.fillColor = m_noFill->isChecked() ? QColor() : m_fillColor->color();
    f.locked = m_locked->isChecked();
    f.hidden = m_hidden->isChecked();
    return f;
}

FormatCellsDialog::BorderEdits FormatCellsDialog::borderEdits() const
{
    BorderEdits e;
    e.changed = m_bordersTouched;
    e.top = m_borderTop->isChecked();
    e.bottom = m_borderBottom->isChecked();
    e.left = m_borderLeft->isChecked();
    e.right = m_borderRight->isChecked();
    e.insideHorizontal = m_borderInsideH->isChecked();
    e.insideVertical = m_borderInsideV->isChecked();
    static const CellBorder::Style styles[] = {CellBorder::Style::Thin,
                                               CellBorder::Style::Medium,
                                               CellBorder::Style::Thick,
                                               CellBorder::Style::Dashed,
                                               CellBorder::Style::Dotted,
                                               CellBorder::Style::Double,
                                               CellBorder::Style::Hair};
    e.line.style = styles[std::clamp(m_borderStyle->currentIndex(), 0, 6)];
    e.line.color = m_borderColor->color() == QColor(Qt::black) ? QColor() : m_borderColor->color();
    return e;
}

bool FormatCellsDialog::mergeRequested() const
{
    return m_merge->isChecked();
}

void FormatCellsDialog::applyChanges(CellFormat &t, const CellFormat &b, const CellFormat &a)
{
#define APPLY(field)                                                                                                                                           \
    if (!(a.field == b.field)) {                                                                                                                               \
        t.field = a.field;                                                                                                                                     \
    }
    APPLY(fontFamily)
    APPLY(fontSize)
    APPLY(bold)
    APPLY(italic)
    APPLY(strikeOut)
    APPLY(underline)
    APPLY(textColor)
    APPLY(fillColor)
    APPLY(horizontalAlignment)
    APPLY(verticalAlignment)
    APPLY(wrapText)
    APPLY(shrinkToFit)
    APPLY(indent)
    APPLY(rotation)
    APPLY(numberFormat)
    APPLY(locked)
    APPLY(hidden)
#undef APPLY
}
