/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-FileCopyrightText: 2022 Jiří Wolker <woljiri@gmail.com>
 * SPDX-FileCopyrightText: 2022 Eugene Popov <popov895@ukr.net>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

// Layout and behaviour follow Ark's and Kate's welcome views (GPL-2.0-or-later).

#include "welcomeview.h"

#include "kolumnsettings.h"

#include <KAboutData>
#include <KIO/OpenFileManagerWindowJob>
#include <KIconLoader>
#include <KLocalizedString>
#include <KUrlLabel>

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QDesktopServices>
#include <QEvent>
#include <QFileInfo>
#include <QGraphicsOpacityEffect>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListView>
#include <QMenu>
#include <QMimeDatabase>
#include <QPushButton>
#include <QStandardItemModel>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace
{
constexpr int UrlRole = Qt::UserRole + 1;
}

WelcomeView::WelcomeView(QWidget *parent)
    : QScrollArea(parent)
{
    setFrameShape(QFrame::NoFrame);
    setWidgetResizable(true);
    setAccessibleName(i18nc("@info:whatsthis accessible name", "Welcome page"));

    auto *contents = new QWidget(this);
    auto *root = new QGridLayout(contents);
    root->setRowStretch(0, 1);
    root->setRowStretch(2, 1);
    root->setColumnStretch(0, 1);
    root->setColumnStretch(2, 1);

    const KAboutData about = KAboutData::applicationData();

    m_content = new QFrame(contents);
    auto *content = new QVBoxLayout(m_content);
    content->setSpacing(content->spacing() * 3);

    // Header: icon, "Welcome to Kolumn" and the short description.
    m_header = new QWidget(m_content);
    auto *header = new QHBoxLayout(m_header);
    header->setContentsMargins(0, 0, 0, 0);
    header->addStretch(1);
    auto *icon = new QLabel(m_header);
    icon->setPixmap(QIcon::fromTheme(about.desktopFileName()).pixmap(KIconLoader::SizeEnormous));
    header->addWidget(icon);
    auto *aboutLayout = new QVBoxLayout;
    aboutLayout->addStretch(1);
    m_title = new QLabel(i18nc("@title %1 is the application name", "Welcome to %1", about.displayName()), m_header);
    aboutLayout->addWidget(m_title);
    aboutLayout->addWidget(new QLabel(about.shortDescription(), m_header));
    aboutLayout->addStretch(1);
    header->addLayout(aboutLayout);
    header->addStretch(1);
    content->addWidget(m_header);

    // Panels: New/Open and recent files on the left, help on the right.
    auto *panels = new QHBoxLayout;
    panels->setSpacing(panels->spacing() * 4);
    auto *recentPanel = new QGridLayout;
    m_newButton = new QPushButton(QIcon::fromTheme(QStringLiteral("document-new")), i18nc("@action:button", "New Workbook"), m_content);
    m_openButton = new QPushButton(QIcon::fromTheme(QStringLiteral("document-open")), i18nc("@action:button", "Open Workbook…"), m_content);
    m_recentTitle = new QLabel(i18nc("@title", "Recent Files"), m_content);
    m_recentTitle->setAlignment(Qt::AlignLeft | Qt::AlignBottom);
    m_clearButton = new QToolButton(m_content);
    m_clearButton->setIcon(QIcon::fromTheme(QStringLiteral("edit-clear-all")));
    m_clearButton->setToolTip(i18nc("@info:tooltip", "Clear Recent Files"));
    m_clearButton->setAccessibleName(m_clearButton->toolTip());
    m_clearButton->setAutoRaise(true);

    m_recentList = new QListView(m_content);
    m_recentList->setMinimumSize(400, 200);
    m_recentList->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_recentList->setAlternatingRowColors(true);
    m_recentList->setContextMenuPolicy(Qt::CustomContextMenu);
    m_recentList->setUniformItemSizes(true);
    m_recentList->setAccessibleName(i18nc("@info:whatsthis accessible name", "Recent files"));
    m_recentModel = new QStandardItemModel(this);
    m_recentList->setModel(m_recentModel);
    // Placeholder in the style of Kirigami's PlaceholderMessage, as in Kate and Ark.
    m_recentPlaceholder = new QLabel(i18nc("@info:placeholder", "No recent files"), m_recentList);
    m_recentPlaceholder->setAlignment(Qt::AlignCenter);
    m_recentPlaceholder->setWordWrap(true);
    m_recentPlaceholder->setMargin(20);
    auto *fade = new QGraphicsOpacityEffect(m_recentPlaceholder);
    fade->setOpacity(0.5);
    m_recentPlaceholder->setGraphicsEffect(fade);
    auto *placeholderLayout = new QVBoxLayout(m_recentList);
    placeholderLayout->addWidget(m_recentPlaceholder);

    recentPanel->addWidget(m_recentTitle, 0, 1);
    recentPanel->addWidget(m_clearButton, 0, 2, Qt::AlignRight);
    recentPanel->addWidget(m_newButton, 1, 0);
    recentPanel->addWidget(m_openButton, 2, 0);
    recentPanel->setRowStretch(3, 1);
    // Normal spacing; a nested layout would otherwise inherit the wide gap between the panels.
    recentPanel->setHorizontalSpacing(style()->pixelMetric(QStyle::PM_LayoutHorizontalSpacing));
    recentPanel->setVerticalSpacing(style()->pixelMetric(QStyle::PM_LayoutVerticalSpacing));
    recentPanel->addWidget(m_recentList, 1, 1, 3, 2);
    panels->addLayout(recentPanel, 1);

    m_helpPanel = new QWidget(m_content);
    auto *help = new QVBoxLayout(m_helpPanel);
    help->setContentsMargins(0, 0, 0, 0);
    m_helpTitle = new QLabel(i18nc("@title", "Help"), m_helpPanel);
    m_helpTitle->setAlignment(Qt::AlignLeft | Qt::AlignBottom);
    help->addWidget(m_helpTitle);
    auto *homepage = new KUrlLabel(m_helpPanel);
    homepage->setText(i18nc("@action:button", "Visit homepage"));
    homepage->setUrl(about.homepage());
    homepage->setGlowEnabled(false);
    help->addWidget(homepage);
    auto *handbook = new KUrlLabel(m_helpPanel);
    handbook->setText(i18nc("@action:button", "Read handbook"));
    handbook->setGlowEnabled(false);
    help->addWidget(handbook);
    help->addStretch(1);
    panels->addWidget(m_helpPanel);
    content->addLayout(panels);

    m_showOnStartup = new QCheckBox(i18nc("@option:check", "Show on startup"), m_content);
    m_showOnStartup->setChecked(KolumnSettings::showStartScreen());
    content->addWidget(m_showOnStartup, 0, Qt::AlignHCenter);

    root->addWidget(m_content, 1, 1);

    m_closeArea = new QWidget(contents);
    auto *closeLayout = new QHBoxLayout(m_closeArea);
    closeLayout->setContentsMargins(0, 0, 0, 0);
    auto *close = new QPushButton(m_closeArea);
    close->setIcon(QIcon::fromTheme(QStringLiteral("window-close")));
    close->setToolTip(i18nc("@info:tooltip", "Close Welcome Page"));
    close->setAccessibleName(close->toolTip());
    close->setFlat(true);
    closeLayout->addWidget(close);
    root->addWidget(m_closeArea, 0, 2, Qt::AlignRight | Qt::AlignTop);

    setWidget(contents);

    connect(m_newButton, &QPushButton::clicked, this, &WelcomeView::newWorkbookRequested);
    connect(m_openButton, &QPushButton::clicked, this, &WelcomeView::openWorkbookRequested);
    connect(m_clearButton, &QToolButton::clicked, this, &WelcomeView::clearRecentUrlsRequested);
    connect(close, &QPushButton::clicked, this, &WelcomeView::closeRequested);
    connect(m_recentList, &QListView::activated, this, [this](const QModelIndex &index) {
        const QUrl url = urlAt(index.row());
        if (url.isValid()) {
            Q_EMIT openUrlRequested(url);
        }
    });
    connect(m_recentList, &QListView::customContextMenuRequested, this, &WelcomeView::showRecentContextMenu);
    connect(homepage, qOverload<>(&KUrlLabel::leftClickedUrl), this, [homepage] {
        QDesktopServices::openUrl(QUrl(homepage->url()));
    });
    connect(handbook, qOverload<>(&KUrlLabel::leftClickedUrl), this, &WelcomeView::handbookRequested);
    connect(m_showOnStartup, &QCheckBox::toggled, this, [](bool checked) {
        KolumnSettings::setShowStartScreen(checked);
        KolumnSettings::self()->save();
    });

    updateFonts();
    updateButtonWidths();
    setRecentUrls({});
}

void WelcomeView::setRecentUrls(const QList<QUrl> &urls)
{
    const QMimeDatabase mimeDatabase;
    m_recentModel->clear();
    for (const QUrl &url : urls) {
        QIcon icon;
        QString name;
        if (url.isLocalFile()) {
            const QFileInfo info(url.toLocalFile());
            icon = QIcon::fromTheme(mimeDatabase.mimeTypeForFile(info).iconName());
            name = info.fileName();
        } else {
            icon = QIcon::fromTheme(QStringLiteral("network-server"));
            name = url.toDisplayString();
        }
        auto *item = new QStandardItem(icon, name);
        item->setToolTip(url.toDisplayString(QUrl::PreferLocalFile));
        item->setData(url, UrlRole);
        m_recentModel->appendRow(item);
    }
    const bool empty = urls.isEmpty();
    m_clearButton->setEnabled(!empty);
    m_recentPlaceholder->setVisible(empty);
}

QUrl WelcomeView::urlAt(int row) const
{
    const QStandardItem *item = m_recentModel->item(row);
    return item ? item->data(UrlRole).toUrl() : QUrl();
}

void WelcomeView::showRecentContextMenu(const QPoint &pos)
{
    const QUrl url = urlAt(m_recentList->indexAt(pos).row());
    if (!url.isValid()) {
        return;
    }
    QMenu menu(this);
    menu.addAction(QIcon::fromTheme(QStringLiteral("edit-copy-path")), i18nc("@action:inmenu", "Copy &Location"), this, [url] {
        QApplication::clipboard()->setText(url.toDisplayString(QUrl::PreferLocalFile));
    });
    QAction *folder = menu.addAction(QIcon::fromTheme(QStringLiteral("document-open-folder")), i18nc("@action:inmenu", "&Open Containing Folder"), this, [url] {
        KIO::highlightInFileManager({url});
    });
    folder->setEnabled(url.isLocalFile());
    menu.addAction(QIcon::fromTheme(QStringLiteral("edit-delete")), i18nc("@action:inmenu", "&Remove"), this, [this, url] {
        Q_EMIT removeRecentUrlRequested(url);
    });
    menu.exec(m_recentList->viewport()->mapToGlobal(pos));
}

bool WelcomeView::event(QEvent *event)
{
    const bool result = QScrollArea::event(event);
    switch (event->type()) {
    case QEvent::FontChange:
    case QEvent::ApplicationFontChange:
        updateFonts();
        updateButtonWidths();
        break;
    case QEvent::Resize:
    case QEvent::Show:
        updateLayout();
        break;
    default:
        break;
    }
    return result;
}

void WelcomeView::updateFonts()
{
    QFont titleFont = font();
    titleFont.setPointSizeF(titleFont.pointSizeF() + 6);
    titleFont.setWeight(QFont::Bold);
    m_title->setFont(titleFont);
    QFont panelTitleFont = font();
    panelTitleFont.setPointSizeF(panelTitleFont.pointSizeF() + 2);
    m_recentTitle->setFont(panelTitleFont);
    m_helpTitle->setFont(panelTitleFont);
    QFont placeholderFont = font();
    placeholderFont.setPointSizeF(placeholderFont.pointSizeF() * 1.3);
    m_recentPlaceholder->setFont(placeholderFont);
}

void WelcomeView::updateButtonWidths()
{
    const int width = std::max(m_newButton->sizeHint().width(), m_openButton->sizeHint().width());
    m_newButton->setFixedWidth(width);
    m_openButton->setFixedWidth(width);
}

void WelcomeView::updateLayout()
{
    if (m_updatingLayout) {
        return;
    }
    m_updatingLayout = true;
    m_helpTitle->setMinimumHeight(m_recentTitle->sizeHint().height());
    const QSize available = viewport()->size();
    // Drop the header first when height runs out, the help column when width does.
    m_header->setVisible(true);
    m_helpPanel->setVisible(true);
    const QSize closeSize = m_closeArea->sizeHint();
    if (m_content->sizeHint().height() + closeSize.height() > available.height()) {
        m_header->setVisible(false);
    }
    if (m_content->sizeHint().width() + 2 * closeSize.width() > available.width()) {
        m_helpPanel->setVisible(false);
    }
    m_updatingLayout = false;
}
