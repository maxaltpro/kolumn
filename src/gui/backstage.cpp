/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "backstage.h"

#include "branding.h"
#include "colorschemes.h"
#include "core/workbook.h"
#include "document.h"
#include "sheetprinter.h"

#include <KConfigGroup>
#include <KFormat>
#include <KLocalizedString>
#include <KSeparator>
#include <KSharedConfig>

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QPainter>
#include <QPrintPreviewWidget>
#include <QPrinter>
#include <QPushButton>
#include <QStackedWidget>
#include <QStyledItemDelegate>
#include <QVariantAnimation>

#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>

namespace
{
// Sidebar entries; the selected one gets a short accent bar at its left edge, as in
// Kirigami's sidebars, unless the whole sidebar is in the accent colour (Malachite).
class NavDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    bool showIndicator = true;

protected:
    void initStyleOption(QStyleOptionViewItem *option, const QModelIndex &index) const override
    {
        QStyledItemDelegate::initStyleOption(option, index);
        // On the accent-coloured sidebar (Malachite) icons take the selected-text colour,
        // which the icon theme applies in QIcon::Selected mode, so they don't stay dark on green.
        if (!showIndicator && !option->icon.isNull()) {
            const qreal dpr = option->widget ? option->widget->devicePixelRatioF() : qApp->devicePixelRatio();
            option->icon = QIcon(option->icon.pixmap(option->decorationSize, dpr, QIcon::Selected));
        }
    }

public:
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        if (!(index.flags() & Qt::ItemIsEnabled)) {
            return; // the spacer: empty space, not even a hover highlight
        }
        QStyledItemDelegate::paint(painter, option, index);
        if (showIndicator && (option.state & QStyle::State_Selected)) {
            const int inset = option.rect.height() / 4;
            const QRectF bar(option.rect.left() + 2, option.rect.top() + inset, 3, option.rect.height() - 2 * inset);
            painter->save();
            painter->setRenderHint(QPainter::Antialiasing);
            painter->setPen(Qt::NoPen);
            painter->setBrush(QApplication::palette().color(QPalette::Highlight));
            painter->drawRoundedRect(bar, 1.5, 1.5);
            painter->restore();
        }
    }
};

constexpr int NavWidth = 180;

// Kirigami.Units.longDuration: 200 ms, scaled by Plasma's animation speed (0 = instant).
int longAnimationDuration()
{
    const KSharedConfigPtr globals = KSharedConfig::openConfig(QStringLiteral("kdeglobals"), KConfig::NoGlobals);
    globals->reparseConfiguration();
    const double factor = globals->group(QStringLiteral("KDE")).readEntry("AnimationDurationFactor", 1.0);
    return std::max(0, qRound(200 * factor));
}

enum NavRole {
    PageRole = Qt::UserRole + 1,
    ActionRole,
};

QToolButton *tile(const QIcon &icon, const QString &text, QWidget *parent)
{
    auto *button = new QToolButton(parent);
    button->setIcon(icon);
    button->setIconSize(QSize(64, 64));
    button->setText(text);
    button->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    button->setAutoRaise(true);
    button->setMinimumSize(140, 120);
    return button;
}
}

Backstage::Backstage(const Actions &actions, QWidget *parent)
    : QWidget(parent)
    , m_actions(actions)
    , m_printer(new QPrinter(QPrinter::HighResolution))
{
    setAccessibleName(i18nc("@info:whatsthis accessible name", "File"));
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    // The sidebar slides in from the left: m_navFrame grows while m_nav stays
    // anchored to its right edge (see eventFilter()).
    m_navFrame = new QWidget(this);
    m_navFrame->setFixedWidth(NavWidth);
    m_navFrame->installEventFilter(this);
    m_nav = new QListWidget(m_navFrame);
    m_nav->setFrameShape(QFrame::NoFrame);
    m_nav->setFocusPolicy(Qt::StrongFocus);
    m_nav->setAccessibleName(i18nc("@info:whatsthis accessible name", "File menu"));
    m_navDelegate = new NavDelegate(m_nav);
    m_nav->setItemDelegate(m_navDelegate);
    m_navAnimation = new QVariantAnimation(this);
    m_navAnimation->setStartValue(0);
    m_navAnimation->setEndValue(NavWidth);
    // Kirigami's drawers (as in System Monitor) use its long duration with this easing.
    m_navAnimation->setEasingCurve(QEasingCurve::OutCubic);
    connect(m_navAnimation, &QVariantAnimation::valueChanged, m_navFrame, [this](const QVariant &value) {
        m_navFrame->setFixedWidth(value.toInt());
    });
    connect(m_navAnimation, &QVariantAnimation::finished, this, [this] {
        if (m_navAnimation->direction() == QAbstractAnimation::Backward) {
            Q_EMIT slidOut();
        }
    });
    QFont navFont = m_nav->font();
    navFont.setPointSizeF(navFont.pointSizeF() * 1.1);
    m_nav->setFont(navFont);

    auto addNav = [this](const QIcon &icon, const QString &text, int page, QAction *action) {
        auto *item = new QListWidgetItem(icon, text, m_nav);
        item->setSizeHint(QSize(0, 40));
        item->setData(PageRole, page);
        item->setData(ActionRole, QVariant::fromValue(static_cast<QObject *>(action)));
        return item;
    };
    addNav(QIcon::fromTheme(QStringLiteral("go-previous")), i18nc("@action back to the workbook", "Back"), -2, nullptr);
    addNav(QIcon::fromTheme(QStringLiteral("go-home")), i18nc("@action backstage page", "Home"), int(Page::Home), nullptr);
    addNav(QIcon::fromTheme(QStringLiteral("document-new")), i18nc("@action backstage page", "New"), int(Page::New), nullptr);
    addNav(QIcon::fromTheme(QStringLiteral("document-open")), i18nc("@action backstage page", "Open"), int(Page::Open), nullptr);
    addNav(QIcon::fromTheme(QStringLiteral("documentinfo"), QIcon::fromTheme(QStringLiteral("document-properties"))),
           i18nc("@action backstage page", "Info"),
           int(Page::Info),
           nullptr);
    addNav(QIcon::fromTheme(QStringLiteral("document-save")), i18nc("@action backstage", "Save"), -1, actions.save);
    addNav(QIcon::fromTheme(QStringLiteral("document-save-as")), i18nc("@action backstage", "Save As"), -1, actions.saveAs);
    addNav(QIcon::fromTheme(QStringLiteral("document-print")), i18nc("@action backstage page", "Print"), int(Page::Print), nullptr);
    addNav(QIcon::fromTheme(QStringLiteral("document-export")), i18nc("@action backstage page", "Export"), int(Page::Export), nullptr);
    addNav(QIcon::fromTheme(QStringLiteral("document-close")), i18nc("@action backstage", "Close"), -1, actions.close);
    // Empty space that pushes Options to the bottom, as in Microsoft Excel (sized in updateNavSpacer()).
    m_navSpacer = new QListWidgetItem(m_nav);
    m_navSpacer->setFlags(Qt::NoItemFlags);
    addNav(QIcon::fromTheme(QStringLiteral("configure")), i18nc("@action backstage", "Options"), -1, actions.options);
    layout->addWidget(m_navFrame);
    m_navSeparator = new KSeparator(Qt::Vertical, this);
    layout->addWidget(m_navSeparator);
    updateNavPalette();
    connect(ColorSchemes::instance(), &ColorSchemes::activeChanged, this, &Backstage::updateNavPalette);

    m_pages = new QStackedWidget(this);
    m_pages->addWidget(createHomePage());
    m_pages->addWidget(createNewPage());
    m_pages->addWidget(createOpenPage());
    m_pages->addWidget(createInfoPage());
    m_pages->addWidget(createPrintPage());
    m_pages->addWidget(createExportPage());
    layout->addWidget(m_pages, 1);

    connect(m_nav, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
        if (!(item->flags() & Qt::ItemIsEnabled)) {
            return; // the spacer: Qt reports clicks on disabled items too
        }
        const int page = item->data(PageRole).toInt();
        auto *action = qobject_cast<QAction *>(item->data(ActionRole).value<QObject *>());
        if (page == -2) {
            Q_EMIT backRequested();
        } else if (action) {
            Q_EMIT backRequested();
            action->trigger();
        } else if (page >= 0) {
            showPage(Page(page));
        }
    });
}

Backstage::~Backstage()
{
    delete m_printer;
}

void Backstage::showPage(Page page)
{
    m_pages->setCurrentIndex(int(page));
    for (int i = 0; i < m_nav->count(); ++i) {
        if (m_nav->item(i)->data(PageRole).toInt() == int(page) && m_nav->item(i)->flags() != Qt::NoItemFlags) {
            m_nav->setCurrentRow(i);
        }
    }
    if (page == Page::Info) {
        refreshInfo();
    } else if (page == Page::Print) {
        refreshPreview();
    } else if (page == Page::Home && m_greeting) {
        const int hour = QTime::currentTime().hour();
        m_greeting->setText(hour < 12       ? i18nc("@title greeting", "Good morning")
                                : hour < 18 ? i18nc("@title greeting", "Good afternoon")
                                            : i18nc("@title greeting", "Good evening"));
    }
    m_nav->setFocus();
}

QWidget *Backstage::pageWithTitle(const QString &title, QWidget *content)
{
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(32, 24, 32, 24);
    auto *heading = new QLabel(title, page);
    QFont font = heading->font();
    font.setPointSizeF(font.pointSizeF() * 2.0);
    heading->setFont(font);
    layout->addWidget(heading);
    layout->addSpacing(12);
    layout->addWidget(content, 1);
    return page;
}

QListWidget *Backstage::createRecentList()
{
    auto *list = new QListWidget;
    list->setFrameShape(QFrame::NoFrame);
    list->setIconSize(QSize(32, 32));
    list->setAccessibleName(i18nc("@info:whatsthis accessible name", "Recent workbooks"));
    // itemActivated honours the desktop's single-/double-click setting.
    connect(list, &QListWidget::itemActivated, this, [this](QListWidgetItem *item) {
        Q_EMIT openUrlRequested(item->data(Qt::UserRole).toUrl());
    });
    m_recentLists.append(list);
    return list;
}

QWidget *Backstage::createHomePage()
{
    auto *content = new QWidget;
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *tiles = new QHBoxLayout;
    auto *blank = tile(QIcon::fromTheme(QStringLiteral("x-office-spreadsheet")), i18nc("@action:button", "Blank workbook"), content);
    connect(blank, &QToolButton::clicked, this, &Backstage::newWorkbookRequested);
    tiles->addWidget(blank);
    tiles->addStretch(1);
    layout->addLayout(tiles);
    auto *recent = new QLabel(i18nc("@title", "Recent"), content);
    QFont bold = recent->font();
    bold.setBold(true);
    recent->setFont(bold);
    layout->addWidget(recent);
    layout->addWidget(createRecentList(), 1);

    QWidget *page = pageWithTitle(i18nc("@title greeting", "Good morning"), content);
    m_greeting = page->findChild<QLabel *>();
    return page;
}

QWidget *Backstage::createNewPage()
{
    auto *content = new QWidget;
    auto *layout = new QHBoxLayout(content);
    auto *blank = tile(QIcon::fromTheme(QStringLiteral("x-office-spreadsheet")), i18nc("@action:button", "Blank workbook"), content);
    connect(blank, &QToolButton::clicked, this, &Backstage::newWorkbookRequested);
    layout->addWidget(blank, 0, Qt::AlignTop);
    layout->addStretch(1);
    return pageWithTitle(i18nc("@title backstage page", "New"), content);
}

QWidget *Backstage::createOpenPage()
{
    auto *content = new QWidget;
    auto *layout = new QHBoxLayout(content);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *left = new QVBoxLayout;
    auto *browse = new QPushButton(QIcon::fromTheme(QStringLiteral("document-open-folder"), QIcon::fromTheme(QStringLiteral("folder-open"))),
                                   i18nc("@action:button", "Browse…"),
                                   content);
    connect(browse, &QPushButton::clicked, this, [this] {
        Q_EMIT backRequested();
        if (m_actions.open) {
            m_actions.open->trigger();
        }
    });
    left->addWidget(browse);
    left->addStretch(1);
    layout->addLayout(left);
    auto *right = new QVBoxLayout;
    right->addWidget(new QLabel(i18nc("@title", "Workbooks"), content));
    right->addWidget(createRecentList(), 1);
    layout->addLayout(right, 1);
    return pageWithTitle(i18nc("@title backstage page", "Open"), content);
}

QWidget *Backstage::createInfoPage()
{
    auto *content = new QWidget;
    m_infoForm = new QFormLayout(content);
    return pageWithTitle(i18nc("@title backstage page", "Info"), content);
}

void Backstage::refreshInfo()
{
    while (m_infoForm->rowCount() > 0) {
        m_infoForm->removeRow(0);
    }
    if (!m_document) {
        return;
    }
    const DocumentProperties &p = m_document->workbook()->properties();
    auto row = [this](const QString &label, const QString &value) {
        auto *v = new QLabel(value.isEmpty() ? i18nc("@info property not set", "—") : value);
        v->setTextInteractionFlags(Qt::TextSelectableByMouse);
        m_infoForm->addRow(label, v);
    };
    row(i18nc("@label", "Name:"), m_document->displayName());
    row(i18nc("@label", "Location:"), m_document->url().toDisplayString(QUrl::PreferLocalFile));
    if (m_document->url().isLocalFile()) {
        const QFileInfo info(m_document->url().toLocalFile());
        row(i18nc("@label", "Size:"), KFormat().formatByteSize(info.size()));
    }
    row(i18nc("@label", "Title:"), p.title);
    row(i18nc("@label", "Author:"), p.creator);
    row(i18nc("@label", "Last modified by:"), p.lastModifiedBy);
    row(i18nc("@label", "Created:"), p.created.isValid() ? QLocale().toString(p.created, QLocale::LongFormat) : QString());
    row(i18nc("@label", "Last modified:"), p.modified.isValid() ? QLocale().toString(p.modified, QLocale::LongFormat) : QString());
    row(i18nc("@label", "Sheets:"), QString::number(m_document->workbook()->sheetCount()));
}

QWidget *Backstage::createPrintPage()
{
    auto *content = new QWidget;
    auto *layout = new QHBoxLayout(content);
    layout->setContentsMargins(0, 0, 0, 0);

    auto *settings = new QVBoxLayout;
    auto *printButton = tile(QIcon::fromTheme(QStringLiteral("document-print")), i18nc("@action:button", "Print"), content);
    connect(printButton, &QToolButton::clicked, this, [this] {
        if (m_actions.print) {
            m_actions.print->trigger();
        }
    });
    settings->addWidget(printButton, 0, Qt::AlignLeft);

    auto *form = new QFormLayout;
    auto *orientation = new QComboBox(content);
    orientation->addItems({i18nc("@item page orientation", "Portrait Orientation"), i18nc("@item page orientation", "Landscape Orientation")});
    auto *paper = new QComboBox(content);
    paper->addItems({QStringLiteral("A4"), QStringLiteral("Letter"), QStringLiteral("Legal"), QStringLiteral("A3"), QStringLiteral("A5")});
    auto *gridlines = new QCheckBox(i18nc("@option:check", "Print gridlines"), content);
    auto *headings = new QCheckBox(i18nc("@option:check", "Print row and column headings"), content);
    form->addRow(i18nc("@label:listbox", "Orientation:"), orientation);
    form->addRow(i18nc("@label:listbox", "Paper:"), paper);
    form->addRow(gridlines);
    form->addRow(headings);
    settings->addLayout(form);
    settings->addStretch(1);
    layout->addLayout(settings);

    m_preview = new QPrintPreviewWidget(m_printer, content);
    connect(m_preview, &QPrintPreviewWidget::paintRequested, this, [this](QPrinter *printer) {
        if (m_document && m_sheet) {
            SheetPrinter(m_document->workbook(), m_sheet, QApplication::font()).print(printer);
        }
    });
    layout->addWidget(m_preview, 1);

    auto apply = [this, orientation, paper, gridlines, headings] {
        if (!m_sheet || !m_document) {
            return;
        }
        PageSetup setup = m_sheet->pageSetup();
        setup.orientation = orientation->currentIndex() == 1 ? QPageLayout::Landscape : QPageLayout::Portrait;
        setup.paperSize = paper->currentText();
        setup.printGridlines = gridlines->isChecked();
        setup.printHeadings = headings->isChecked();
        if (setup.orientation != m_sheet->pageSetup().orientation || setup.paperSize != m_sheet->pageSetup().paperSize
            || setup.printGridlines != m_sheet->pageSetup().printGridlines || setup.printHeadings != m_sheet->pageSetup().printHeadings) {
            m_document->workbook()->modifySheet(
                m_sheet,
                [setup](Sheet *s) {
                    s->setPageSetup(setup);
                },
                i18nc("@action undo text", "Page Setup"));
            Q_EMIT pageSetupChanged();
        }
        refreshPreview();
    };
    connect(orientation, &QComboBox::currentIndexChanged, this, apply);
    connect(paper, &QComboBox::currentIndexChanged, this, apply);
    connect(gridlines, &QCheckBox::toggled, this, apply);
    connect(headings, &QCheckBox::toggled, this, apply);

    // Keep the controls in sync when the page is shown.
    connect(m_pages, &QStackedWidget::currentChanged, this, [this, orientation, paper, gridlines, headings](int index) {
        if (index != int(Page::Print) || !m_sheet) {
            return;
        }
        const PageSetup &setup = m_sheet->pageSetup();
        const QSignalBlocker b1(orientation), b2(paper), b3(gridlines), b4(headings);
        orientation->setCurrentIndex(setup.orientation == QPageLayout::Landscape ? 1 : 0);
        const QString defaultPaper = QLocale().measurementSystem() == QLocale::MetricSystem ? QStringLiteral("A4") : QStringLiteral("Letter");
        paper->setCurrentText(setup.paperSize.isEmpty() ? defaultPaper : setup.paperSize);
        gridlines->setChecked(setup.printGridlines);
        headings->setChecked(setup.printHeadings);
    });
    return pageWithTitle(i18nc("@title backstage page", "Print"), content);
}

void Backstage::refreshPreview()
{
    if (m_preview && m_document && m_sheet) {
        SheetPrinter(m_document->workbook(), m_sheet, QApplication::font()).configure(m_printer);
        m_preview->updatePreview();
    }
}

QWidget *Backstage::createExportPage()
{
    auto *content = new QWidget;
    auto *layout = new QVBoxLayout(content);
    auto *pdf = new QPushButton(QIcon::fromTheme(QStringLiteral("application-pdf")), i18nc("@action:button", "Create PDF Document…"), content);
    connect(pdf, &QPushButton::clicked, this, [this] {
        Q_EMIT backRequested();
        Q_EMIT exportPdfRequested();
    });
    layout->addWidget(pdf, 0, Qt::AlignLeft);
    layout->addSpacing(16);
    layout->addWidget(new QLabel(i18nc("@title", "Change File Type"), content));
    auto *xlsx = new QPushButton(QIcon::fromTheme(QStringLiteral("application-vnd.openxmlformats-officedocument.spreadsheetml.sheet")),
                                 i18nc("@action:button", "Microsoft Excel Workbook (*.xlsx)"),
                                 content);
    auto *ods = new QPushButton(QIcon::fromTheme(QStringLiteral("application-vnd.oasis.opendocument.spreadsheet")),
                                i18nc("@action:button", "OpenDocument Spreadsheet (*.ods)"),
                                content);
    connect(xlsx, &QPushButton::clicked, this, [this] {
        Q_EMIT backRequested();
        Q_EMIT changeFileTypeRequested(DocumentIO::Format::Xlsx);
    });
    connect(ods, &QPushButton::clicked, this, [this] {
        Q_EMIT backRequested();
        Q_EMIT changeFileTypeRequested(DocumentIO::Format::Ods);
    });
    layout->addWidget(xlsx, 0, Qt::AlignLeft);
    layout->addWidget(ods, 0, Qt::AlignLeft);
    layout->addStretch(1);
    return pageWithTitle(i18nc("@title backstage page", "Export"), content);
}

void Backstage::setRecentUrls(const QList<QUrl> &urls)
{
    m_recentUrls = urls;
    for (QListWidget *list : std::as_const(m_recentLists)) {
        list->clear();
        for (const QUrl &url : urls) {
            auto *item = new QListWidgetItem(QIcon::fromTheme(QStringLiteral("x-office-spreadsheet")),
                                             url.fileName() + u'\n' + url.adjusted(QUrl::RemoveFilename).toDisplayString(QUrl::PreferLocalFile),
                                             list);
            item->setData(Qt::UserRole, url);
            item->setToolTip(url.toDisplayString(QUrl::PreferLocalFile));
        }
        if (urls.isEmpty()) {
            auto *item = new QListWidgetItem(i18nc("@info", "You haven't opened any workbooks recently."), list);
            item->setFlags(Qt::NoItemFlags);
        }
    }
}

void Backstage::setDocument(Document *document, Sheet *currentSheet)
{
    m_document = document;
    m_sheet = currentSheet;
}

void Backstage::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        Q_EMIT backRequested();
        return;
    }
    QWidget::keyPressEvent(event);
}

void Backstage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    m_navAnimation->stop();
    slideIn();
}

void Backstage::slideIn()
{
    if (m_navAnimation->state() == QAbstractAnimation::Running) {
        m_navAnimation->setDirection(QAbstractAnimation::Forward); // turn around where it is
        return;
    }
    const int duration = longAnimationDuration();
    if (duration == 0) {
        m_navFrame->setFixedWidth(NavWidth);
        return;
    }
    m_navFrame->setFixedWidth(0);
    m_navAnimation->setDuration(duration);
    m_navAnimation->setDirection(QAbstractAnimation::Forward);
    m_navAnimation->start();
}

void Backstage::slideOut()
{
    // Played backwards, the slide-in's ease-out becomes an ease-in: exits accelerate.
    if (m_navAnimation->state() == QAbstractAnimation::Running) {
        m_navAnimation->setDirection(QAbstractAnimation::Backward);
        return;
    }
    const int duration = longAnimationDuration();
    if (duration == 0) {
        m_navFrame->setFixedWidth(0);
        Q_EMIT slidOut();
        return;
    }
    m_navAnimation->setDuration(duration);
    m_navAnimation->setDirection(QAbstractAnimation::Backward);
    m_navAnimation->start();
}

void Backstage::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    // Windows get ApplicationPaletteChange, child widgets PaletteChange.
    if (event->type() == QEvent::PaletteChange || event->type() == QEvent::ApplicationPaletteChange) {
        updateNavPalette();
    }
}

bool Backstage::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_navFrame && event->type() == QEvent::Resize) {
        m_nav->setGeometry(m_navFrame->width() - NavWidth, 0, NavWidth, m_navFrame->height());
        updateNavSpacer();
    }
    return QWidget::eventFilter(watched, event);
}

void Backstage::updateNavPalette()
{
    // The window colours with a gentle accent; the full accent only for Malachite,
    // whose green sidebar goes with its green title bar (like Microsoft Excel's Colorful theme).
    const bool malachite = ColorSchemes::instance()->activeId() == ColorSchemes::MalachiteId;
    const QPalette scheme = QApplication::palette();
    m_nav->setPalette(malachite ? Branding::accentPalette(scheme) : Branding::gentleAccentPalette(scheme));
    static_cast<NavDelegate *>(m_navDelegate)->showIndicator = !malachite;
    m_navSeparator->setVisible(!malachite);
    m_nav->viewport()->update();
}

void Backstage::updateNavSpacer()
{
    int used = 0;
    for (int row = 0; row < m_nav->count(); ++row) {
        if (m_nav->item(row) != m_navSpacer) {
            used += m_nav->item(row)->sizeHint().height();
        }
    }
    const int height = std::max(0, m_nav->viewport()->height() - used);
    if (m_navSpacer->sizeHint().height() != height) {
        m_navSpacer->setSizeHint(QSize(0, height));
    }
}
