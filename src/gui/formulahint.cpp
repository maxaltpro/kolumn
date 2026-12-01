/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "formulahint.h"

#include "core/formula/evaluator.h"
#include "kolumnsettings.h"

#include <QLineEdit>
#include <QToolTip>

namespace FormulaHint
{

QString hintFor(const QString &text, int cursor)
{
    if (!text.startsWith(u'=')) {
        return QString();
    }
    // Walk backwards to find the innermost unclosed "NAME(" and count separators.
    int depth = 0;
    int argument = 0;
    bool inString = false;
    for (int i = std::min(cursor, int(text.size())) - 1; i > 0; --i) {
        const QChar ch = text[i];
        if (ch == u'"') {
            inString = !inString;
            continue;
        }
        if (inString) {
            continue;
        }
        if (ch == u')') {
            ++depth;
        } else if (ch == u'(') {
            if (depth > 0) {
                --depth;
                continue;
            }
            int start = i;
            while (start > 1 && (text[start - 1].isLetterOrNumber() || text[start - 1] == u'.' || text[start - 1] == u'_')) {
                --start;
            }
            const QString name = Formula::canonicalFunctionName(text.mid(start, i - start));
            const Formula::FunctionInfo *info = Formula::findFunction(name);
            if (!info) {
                return QString();
            }
            // "SUM(number1, [number2], …)" → bold the current argument.
            const QString syntax = QString::fromUtf8(info->syntax);
            const qsizetype open = syntax.indexOf(u'(');
            const QStringList args = syntax.mid(open + 1, syntax.size() - open - 2).split(QStringLiteral(", "));
            QStringList rendered;
            for (int a = 0; a < args.size(); ++a) {
                const bool current = a == argument || (a == args.size() - 1 && argument >= args.size() && args.last().contains(u'…'));
                rendered.append(current ? QStringLiteral("<b>%1</b>").arg(args[a].toHtmlEscaped()) : args[a].toHtmlEscaped());
            }
            return QStringLiteral("%1(%2)").arg(QString::fromLatin1(info->name), rendered.join(QStringLiteral(", ")));
        } else if (ch == u',' && depth == 0) {
            ++argument;
        }
    }
    return QString();
}

void update(QLineEdit *editor)
{
    if (!KolumnSettings::showFormulaTooltips()) {
        return;
    }
    const QString hint = hintFor(editor->text(), editor->cursorPosition());
    if (hint.isEmpty()) {
        QToolTip::hideText();
        return;
    }
    QToolTip::showText(editor->mapToGlobal(QPoint(0, editor->height())), hint, editor);
}

bool expectsReference(const QString &text, int cursor)
{
    if (!text.startsWith(u'=') || cursor <= 0) {
        return false;
    }
    int i = cursor - 1;
    while (i > 0 && text[i] == u' ') {
        --i;
    }
    const QChar ch = text[i];
    return i == 0 || QStringView(u"+-*/^&=<>(,:;").contains(ch);
}

} // namespace FormulaHint
