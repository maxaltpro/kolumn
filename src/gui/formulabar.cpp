/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "formulabar.h"

#include "formulahint.h"

#include <KLocalizedString>

#include <QAction>
#include <QComboBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLineEdit>
#include <QToolButton>

FormulaBar::FormulaBar(QAction *insertFunctionAction, QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(4, 3, 4, 3);
    layout->setSpacing(2);

    m_nameBox = new QComboBox(this);
    m_nameBox->setEditable(true);
    m_nameBox->setInsertPolicy(QComboBox::NoInsert);
    m_nameBox->setMinimumContentsLength(10);
    m_nameBox->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_nameBox->setToolTip(i18nc("@info:tooltip", "Name Box: type a cell reference such as B7 or A1:C10 and press Enter to go there"));
    m_nameBox->setAccessibleName(i18nc("@info:whatsthis accessible name", "Name Box"));
    connect(m_nameBox->lineEdit(), &QLineEdit::returnPressed, this, [this] {
        Q_EMIT goToRequested(m_nameBox->currentText().trimmed());
    });
    layout->addWidget(m_nameBox);

    auto makeButton = [this](const QString &icon, const QString &text) {
        auto *b = new QToolButton(this);
        b->setAutoRaise(true);
        b->setIcon(QIcon::fromTheme(icon));
        b->setToolTip(text);
        b->setAccessibleName(text);
        return b;
    };
    m_cancel = makeButton(QStringLiteral("dialog-cancel"), i18nc("@action:button", "Cancel"));
    m_enter = makeButton(QStringLiteral("dialog-ok-apply"), i18nc("@action:button", "Enter"));
    m_function = new QToolButton(this);
    m_function->setAutoRaise(true);
    m_function->setDefaultAction(insertFunctionAction);
    m_function->setToolButtonStyle(Qt::ToolButtonTextOnly);
    m_function->setText(QStringLiteral("𝑓x"));
    QFont italic = m_function->font();
    italic.setItalic(true);
    m_function->setFont(italic);
    setEditingButtonsEnabled(false);
    layout->addWidget(m_cancel);
    layout->addWidget(m_enter);
    layout->addWidget(m_function);

    m_editor = new QLineEdit(this);
    m_editor->setAccessibleName(i18nc("@info:whatsthis accessible name", "Formula Bar"));
    m_editor->setToolTip(i18nc("@info:tooltip", "Formula Bar: shows and edits the contents of the active cell"));
    m_editor->installEventFilter(this);
    layout->addWidget(m_editor, 1);

    connect(m_editor, &QLineEdit::textEdited, this, [this] {
        if (!m_editing) {
            m_editing = true;
            setEditingButtonsEnabled(true);
            Q_EMIT editingStarted();
        }
        FormulaHint::update(m_editor);
    });
    connect(m_cancel, &QToolButton::clicked, this, [this] {
        m_editor->setText(m_original);
        m_editing = false;
        setEditingButtonsEnabled(false);
        Q_EMIT cancelled();
    });
    connect(m_enter, &QToolButton::clicked, this, [this] {
        m_editing = false;
        setEditingButtonsEnabled(false);
        Q_EMIT committed(m_editor->text());
    });
}

void FormulaBar::setReference(const QString &reference)
{
    m_nameBox->setEditText(reference);
}

void FormulaBar::setContent(const QString &text)
{
    m_original = text;
    m_editing = false;
    setEditingButtonsEnabled(false);
    m_editor->setText(text);
    m_editor->setCursorPosition(0);
}

QString FormulaBar::content() const
{
    return m_editor->text();
}

void FormulaBar::mirror(const QString &text)
{
    m_editor->setText(text);
}

void FormulaBar::setEditingButtonsEnabled(bool enabled)
{
    m_cancel->setEnabled(enabled);
    m_enter->setEnabled(enabled);
}

void FormulaBar::focusNameBox()
{
    m_nameBox->setFocus();
    m_nameBox->lineEdit()->selectAll();
}

bool FormulaBar::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_editor && event->type() == QEvent::KeyPress) {
        auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
            m_editing = false;
            setEditingButtonsEnabled(false);
            Q_EMIT committed(m_editor->text());
            return true;
        }
        if (key->key() == Qt::Key_Escape) {
            m_editor->setText(m_original);
            m_editing = false;
            setEditingButtonsEnabled(false);
            Q_EMIT cancelled();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}
