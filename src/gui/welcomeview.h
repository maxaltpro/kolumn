/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-FileCopyrightText: 2022 Jiří Wolker <woljiri@gmail.com>
 * SPDX-FileCopyrightText: 2022 Eugene Popov <popov895@ukr.net>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef WELCOMEVIEW_H
#define WELCOMEVIEW_H

#include <QList>
#include <QScrollArea>
#include <QUrl>

class QCheckBox;
class QFrame;
class QLabel;
class QListView;
class QPushButton;
class QStandardItemModel;
class QToolButton;

/**
 * The welcome page shown when Kolumn starts without a file, laid out like the
 * welcome views of Kate, KWrite and Ark: application icon and title, New and
 * Open buttons, recent files, help links and a "Show on startup" option.
 */
class WelcomeView : public QScrollArea
{
    Q_OBJECT

public:
    explicit WelcomeView(QWidget *parent = nullptr);

    void setRecentUrls(const QList<QUrl> &urls);

Q_SIGNALS:
    void newWorkbookRequested();
    void openWorkbookRequested();
    void openUrlRequested(const QUrl &url);
    void removeRecentUrlRequested(const QUrl &url);
    void clearRecentUrlsRequested();
    void handbookRequested();
    void closeRequested();

protected:
    bool event(QEvent *event) override;

private:
    void updateFonts();
    void updateButtonWidths();
    /// Hides the header and help column when the window is too small for them, as Kate does.
    void updateLayout();
    void showRecentContextMenu(const QPoint &pos);
    QUrl urlAt(int row) const;

    QFrame *m_content;
    QWidget *m_header;
    QLabel *m_title;
    QLabel *m_recentTitle;
    QLabel *m_helpTitle;
    QWidget *m_helpPanel;
    QPushButton *m_newButton;
    QPushButton *m_openButton;
    QToolButton *m_clearButton;
    QListView *m_recentList;
    QLabel *m_recentPlaceholder;
    QStandardItemModel *m_recentModel;
    QCheckBox *m_showOnStartup;
    QWidget *m_closeArea;
    bool m_updatingLayout = false;
};

#endif // WELCOMEVIEW_H
