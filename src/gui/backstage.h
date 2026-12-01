/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef BACKSTAGE_H
#define BACKSTAGE_H

#include "io/documentio.h"

#include <QUrl>
#include <QWidget>

class Document;
class QAction;
class QLabel;
class QListWidget;
class QListWidgetItem;
class QPrinter;
class QPrintPreviewWidget;
class QStackedWidget;
class QStyledItemDelegate;
class QVariantAnimation;
class QFormLayout;
class Sheet;

/**
 * The File tab's full-window view ("backstage"), as in Office: Home, New,
 * Open, Info, Save, Save As, Print, Export, Close and Options.
 */
class Backstage : public QWidget
{
    Q_OBJECT

public:
    struct Actions {
        QAction *open = nullptr;
        QAction *save = nullptr;
        QAction *saveAs = nullptr;
        QAction *close = nullptr;
        QAction *options = nullptr;
        QAction *print = nullptr;
    };

    Backstage(const Actions &actions, QWidget *parent = nullptr);
    ~Backstage() override;

    enum class Page {
        Home,
        New,
        Open,
        Info,
        Print,
        Export,
    };
    void showPage(Page page);

    void setRecentUrls(const QList<QUrl> &urls);
    void setDocument(Document *document, Sheet *currentSheet);

    /// Slides the sidebar in (also done when shown). Reverses a slide-out in progress.
    void slideIn();
    /// Slides the sidebar out, then emits slidOut(). Reverses a slide-in in progress.
    void slideOut();

Q_SIGNALS:
    void backRequested();
    void newWorkbookRequested();
    void openUrlRequested(const QUrl &url);
    void exportPdfRequested();
    void changeFileTypeRequested(DocumentIO::Format format);
    void pageSetupChanged();
    /// The sidebar has slid out: the view can be switched away now.
    void slidOut();

protected:
    void keyPressEvent(QKeyEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void changeEvent(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QWidget *createHomePage();
    QWidget *createNewPage();
    QWidget *createOpenPage();
    QWidget *createInfoPage();
    QWidget *createPrintPage();
    QWidget *createExportPage();
    QWidget *pageWithTitle(const QString &title, QWidget *content);
    QListWidget *createRecentList();
    void refreshInfo();
    void refreshPreview();
    void updateNavPalette();
    void updateNavSpacer();

    Actions m_actions;
    QListWidget *m_nav;
    QListWidgetItem *m_navSpacer;
    QStyledItemDelegate *m_navDelegate;
    QWidget *m_navSeparator;
    QWidget *m_navFrame; ///< Clips m_nav while it slides in.
    QVariantAnimation *m_navAnimation;
    QStackedWidget *m_pages;
    QList<QListWidget *> m_recentLists;
    QList<QUrl> m_recentUrls;
    Document *m_document = nullptr;
    Sheet *m_sheet = nullptr;
    QFormLayout *m_infoForm = nullptr;
    QPrinter *m_printer;
    QPrintPreviewWidget *m_preview = nullptr;
    QLabel *m_greeting = nullptr;
};

#endif // BACKSTAGE_H
