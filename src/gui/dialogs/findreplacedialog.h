/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FINDREPLACEDIALOG_H
#define FINDREPLACEDIALOG_H

#include "core/search.h"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTabBar;
class QTreeWidget;
class QWidget;

/**
 * Find and Replace (Ctrl+F / Ctrl+H), with Microsoft Excel's tabs and options.
 * Non-modal: the sheet stays usable while it is open.
 */
class FindReplaceDialog : public QDialog
{
    Q_OBJECT

public:
    explicit FindReplaceDialog(QWidget *parent = nullptr);

    void showFind();
    void showReplace();
    Search::Options options() const;
    QString replacement() const;
    void setResults(const QList<Search::Match> &matches);
    void setStatus(const QString &text);

Q_SIGNALS:
    void findNextRequested(bool backwards);
    void findAllRequested();
    void replaceRequested();
    void replaceAllRequested();
    void matchActivated(const Search::Match &match);

private:
    void setReplaceMode(bool replace);

    QTabBar *m_tabs;
    QLineEdit *m_find;
    QLabel *m_replaceLabel;
    QLineEdit *m_replace;
    QPushButton *m_optionsButton;
    QWidget *m_options;
    QComboBox *m_within;
    QComboBox *m_searchOrder;
    QComboBox *m_lookIn;
    QCheckBox *m_matchCase;
    QCheckBox *m_entireCell;
    QPushButton *m_replaceAllButton;
    QPushButton *m_replaceButton;
    QTreeWidget *m_results;
    QLabel *m_status;
    QList<Search::Match> m_matches;
};

#endif // FINDREPLACEDIALOG_H
