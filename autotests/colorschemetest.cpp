/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "gui/backstage.h"
#include "gui/colorschemes.h"
#include "gui/mainwindow.h"
#include "gui/ribbon/ribbon.h"
#include "gui/sheetview.h"
#include "gui/titlestrip.h"
#include "kolumnsettings.h"

#include <KActionCollection>
#include <KActionMenu>
#include <KColorSchemeManager>
#include <KColorSchemeModel>
#include <KConfigGroup>
#include <KLocalizedString>
#include <KSharedConfig>

#include <QApplication>
#include <QHeaderView>
#include <QListWidget>
#include <QMenu>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTabBar>
#include <QTest>
#include <QToolButton>

#include <cmath>

class ColorSchemeTest : public QObject
{
    Q_OBJECT

private:
    MainWindow *m_window = nullptr;

    static QString schemePath()
    {
        return qApp->property("KDE_COLOR_SCHEME_PATH").toString();
    }
    static QColor highlight()
    {
        return qApp->palette().color(QPalette::Active, QPalette::Highlight);
    }
    KActionMenu *menu() const
    {
        return qobject_cast<KActionMenu *>(m_window->actionCollection()->action(QStringLiteral("colorscheme_menu")));
    }
    QList<QAction *> schemeActions() const
    {
        QList<QAction *> result;
        for (QAction *a : menu()->menu()->actions()) {
            if (!a->isSeparator()) {
                result.append(a);
            }
        }
        return result;
    }
    QString checkedId() const
    {
        for (QAction *a : schemeActions()) {
            if (a->isChecked()) {
                return a->data().toString();
            }
        }
        return QStringLiteral("<none>");
    }
    QAction *schemeAction(const QString &id) const
    {
        for (QAction *a : schemeActions()) {
            if (a->data().toString() == id) {
                return a;
            }
        }
        return nullptr;
    }

private Q_SLOTS:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        KLocalizedString::setApplicationDomain("kolumn");
        KolumnSettings::setColorScheme(QString());
        ColorSchemes::instance()->restore();
        m_window = new MainWindow;
        m_window->newDocument();
        QVERIFY(menu());
    }

    void malachiteFile()
    {
        const QString path = ColorSchemes::malachitePath();
        QVERIFY(!path.isEmpty());
        const KSharedConfigPtr config = KSharedConfig::openConfig(path, KConfig::SimpleConfig);
        // The decoration uses [WM] only when there is no header colour set.
        QVERIFY(!config->hasGroup(QStringLiteral("Colors:Header")));
        QCOMPARE(config->group(QStringLiteral("WM")).readEntry("activeBackground", QColor()), QColor(30, 123, 52));
        QCOMPARE(config->group(QStringLiteral("General")).readEntry("accentActiveTitlebar", true), false);
    }

    void menuListsDesktopSchemesAndMalachite()
    {
        const QAbstractItemModel *model = KColorSchemeManager::instance()->model();
        const QList<QAction *> actions = schemeActions();
        QCOMPARE(actions.size(), model->rowCount() + 1);
        QVERIFY(actions.at(0)->data().toString().isEmpty()); // Default
        QCOMPARE(actions.at(1)->data().toString(), ColorSchemes::MalachiteId);
        for (int row = 1; row < model->rowCount(); ++row) {
            QVERIFY(schemeAction(model->index(row, 0).data(KColorSchemeModel::IdRole).toString()));
        }
        QVERIFY(schemeAction(QStringLiteral("BreezeDark")));
        QCOMPARE(checkedId(), QString());
    }

    void settingsButtonOffersMenu()
    {
        auto *button = m_window->findChild<QToolButton *>(QStringLiteral("settingsMenuButton"));
        QVERIFY(button);
        QVERIFY(button->menu()->actions().contains(menu()));
    }

    void switchingSchemes()
    {
        ColorSchemes *schemes = ColorSchemes::instance();

        schemeAction(QStringLiteral("BreezeDark"))->trigger();
        QVERIFY(schemePath().endsWith(u"/BreezeDark.colors"));
        QVERIFY(qGray(qApp->palette().color(QPalette::Window).rgb()) < 100);
        QCOMPARE(checkedId(), QStringLiteral("BreezeDark"));
        QCOMPARE(KolumnSettings::colorScheme(), QStringLiteral("BreezeDark"));

        schemeAction(ColorSchemes::MalachiteId)->trigger();
        QCOMPARE(schemePath(), ColorSchemes::malachitePath());
        QCOMPARE(highlight(), QColor(30, 123, 52));
        QVERIFY(qGray(qApp->palette().color(QPalette::Window).rgb()) > 200);
        QCOMPARE(checkedId(), ColorSchemes::MalachiteId);
        QCOMPARE(KolumnSettings::colorScheme(), ColorSchemes::MalachiteId);

        // Back to the scheme KColorSchemeManager last applied: it must apply it again.
        schemeAction(QStringLiteral("BreezeDark"))->trigger();
        QVERIFY(schemePath().endsWith(u"/BreezeDark.colors"));
        QVERIFY(highlight() != QColor(30, 123, 52));
        QVERIFY(qGray(qApp->palette().color(QPalette::Window).rgb()) < 100);

        schemeAction(ColorSchemes::MalachiteId)->trigger();
        schemeAction(QString())->trigger();
        QCOMPARE(schemes->activeId(), QString());
        QVERIFY(schemePath() != ColorSchemes::malachitePath());
        QVERIFY(highlight() != QColor(30, 123, 52));
        QCOMPARE(checkedId(), QString());
        QCOMPARE(KolumnSettings::colorScheme(), QString());
    }

    void secondWindowStaysInSync()
    {
        auto *other = new MainWindow;
        other->newDocument();
        ColorSchemes::instance()->activate(ColorSchemes::MalachiteId);
        auto *otherMenu = qobject_cast<KActionMenu *>(other->actionCollection()->action(QStringLiteral("colorscheme_menu")));
        QVERIFY(otherMenu);
        int checked = 0;
        for (QAction *a : otherMenu->menu()->actions()) {
            if (a->isChecked()) {
                ++checked;
                QCOMPARE(a->data().toString(), ColorSchemes::MalachiteId);
            }
        }
        QCOMPARE(checked, 1);
        QCOMPARE(checkedId(), ColorSchemes::MalachiteId);
        delete other;
    }

    void accentSurfacesFollowTheScheme()
    {
        // The File view sidebar uses the scheme's accent, never a colour of Kolumn's own;
        // the File button is a plain tab in the scheme's colours.
        auto *ribbonTabs = m_window->findChild<Ribbon *>()->findChild<QTabBar *>(QString(), Qt::FindDirectChildrenOnly);
        QListWidget *sidebar = nullptr;
        for (auto *list : m_window->findChild<Backstage *>()->findChildren<QListWidget *>()) {
            if (list->accessibleName() == i18nc("@info:whatsthis accessible name", "File menu")) {
                sidebar = list;
            }
        }
        QVERIFY(sidebar);
        const auto luminance = [](const QColor &c) {
            const auto channel = [](double v) {
                return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
            };
            return 0.2126 * channel(c.redF()) + 0.7152 * channel(c.greenF()) + 0.0722 * channel(c.blueF());
        };
        const auto contrastRatio = [&](const QColor &a, const QColor &b) {
            const double la = luminance(a), lb = luminance(b);
            return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
        };
        for (const QString &id : {QStringLiteral("BreezeLight"), QStringLiteral("BreezeDark"), ColorSchemes::MalachiteId, QString()}) {
            ColorSchemes::instance()->activate(id);
            QCoreApplication::sendPostedEvents(); // Qt delivers palette changes to widgets as posted events
            QCoreApplication::processEvents();
            const QPalette app = qApp->palette();
            // The grid follows as well, every time (a full palette copy used to pin it after the first change).
            auto *view = m_window->findChild<SheetView *>();
            QCOMPARE(view->selectionColor(), app.color(QPalette::Highlight));
            QCOMPARE(view->palette().color(QPalette::Base), app.color(QPalette::Base));
            QCOMPARE(view->horizontalHeader()->palette().color(QPalette::Highlight), app.color(QPalette::Highlight));
            QCOMPARE(view->horizontalHeader()->palette().color(QPalette::Button), app.color(QPalette::Button));
            QCOMPARE(ribbonTabs->palette().resolveMask(), QPalette::ResolveMask(0));
            const QPalette side = sidebar->palette();
            if (id == ColorSchemes::MalachiteId) {
                // Malachite: the green sidebar goes with the green title bar.
                QCOMPARE(side.color(QPalette::Active, QPalette::Base), QColor(30, 123, 52));
                QCOMPARE(side.color(QPalette::Active, QPalette::Text), app.color(QPalette::Active, QPalette::HighlightedText));
            } else {
                // Otherwise the window colours, with only a gentle accent tint on the selection.
                for (const auto group : {QPalette::Active, QPalette::Inactive}) {
                    QCOMPARE(side.color(group, QPalette::Base), app.color(group, QPalette::Window));
                    QCOMPARE(side.color(group, QPalette::Text), app.color(group, QPalette::WindowText));
                    QVERIFY(side.color(group, QPalette::Highlight) != app.color(group, QPalette::Highlight));
                    QVERIFY(side.color(group, QPalette::Highlight) != app.color(group, QPalette::Window));
                }
            }
            // Selected entries stay readable (WCAG AA for text).
            QVERIFY2(contrastRatio(side.color(QPalette::Active, QPalette::HighlightedText), side.color(QPalette::Active, QPalette::Highlight)) >= 4.5,
                     qPrintable(id));
            QVERIFY2(contrastRatio(side.color(QPalette::Active, QPalette::Text), side.color(QPalette::Active, QPalette::Base)) >= 4.5, qPrintable(id));
            if (qEnvironmentVariableIsSet("SIDEBAR_SCREENSHOTS")) {
                auto *backstage = m_window->findChild<Backstage *>();
                m_window->resize(900, 560);
                m_window->show();
                QTest::mouseClick(ribbonTabs, Qt::LeftButton, {}, ribbonTabs->tabRect(Ribbon::FileTab).center());
                QTRY_VERIFY(backstage->isVisible());
                backstage->showPage(Backstage::Page::Info);
                QTRY_COMPARE(sidebar->parentWidget()->width(), sidebar->width());
                QCoreApplication::processEvents();
                m_window->grab().save(qEnvironmentVariable("SIDEBAR_SCREENSHOTS") + u'/' + (id.isEmpty() ? QStringLiteral("default") : id)
                                      + QStringLiteral(".png"));
                QTest::keyClick(sidebar, Qt::Key_Escape);
                QTRY_VERIFY(!backstage->isVisible());
            }
        }
    }

    void titleStripMatchesTitleBar()
    {
        // The title strip continues the title bar: right under it, in its colours, for every scheme.
        auto *strip = m_window->findChild<TitleStrip *>();
        QVERIFY(strip);
        m_window->resize(900, 560);
        m_window->show();
        QVERIFY(QTest::qWaitForWindowExposed(m_window));
        QCOMPARE(strip->mapTo(m_window, QPoint(0, 0)), QPoint(0, 0));
        QCOMPARE(strip->width(), m_window->width());

        const auto headerColor = [](const QString &id, const QString &group) {
            const QString file = QStandardPaths::locate(QStandardPaths::GenericDataLocation, QStringLiteral("color-schemes/%1.colors").arg(id));
            return KConfigGroup(KSharedConfig::openConfig(file, KConfig::SimpleConfig), group).readEntry("BackgroundNormal", QColor());
        };
        struct Expected {
            QString id;
            QColor active;
            QColor inactive;
        };
        const QList<Expected> schemes = {
            // Schemes with a Header colour set: the decoration uses it.
            {QStringLiteral("BreezeLight"),
             headerColor(QStringLiteral("BreezeLight"), QStringLiteral("Colors:Header")),
             headerColor(QStringLiteral("BreezeLight"), QStringLiteral("Colors:Header][Inactive"))},
            {QStringLiteral("BreezeDark"),
             headerColor(QStringLiteral("BreezeDark"), QStringLiteral("Colors:Header")),
             headerColor(QStringLiteral("BreezeDark"), QStringLiteral("Colors:Header][Inactive"))},
            // Without one, [WM]: Malachite's green title bar.
            {ColorSchemes::MalachiteId, QColor(30, 123, 52), QColor()},
            {QString(), QColor(), QColor()},
        };
        for (const Expected &e : schemes) {
            ColorSchemes::instance()->activate(e.id);
            QCoreApplication::sendPostedEvents();
            QCoreApplication::processEvents();
            const TitleStrip::Colors colors = TitleStrip::titleBarColors();
            if (e.active.isValid()) {
                QCOMPARE(colors.activeBackground, e.active);
            }
            if (e.inactive.isValid()) {
                QCOMPARE(colors.inactiveBackground, e.inactive);
            }
            const QPalette pal = strip->palette();
            QCOMPARE(pal.color(QPalette::Active, QPalette::Window), colors.activeBackground);
            QCOMPARE(pal.color(QPalette::Inactive, QPalette::Window), colors.inactiveBackground);
            QCOMPARE(pal.color(QPalette::Active, QPalette::ButtonText), colors.activeForeground);
            QVERIFY(strip->autoFillBackground());
            // Only the title bar roles are set: the Search box keeps the scheme's field colours.
            QCOMPARE(pal.color(QPalette::Base), qApp->palette().color(QPalette::Base));
            // Malachite's dark icons would vanish on its green: they take the title bar's text colour.
            // (The desktop's own scheme isn't checked: in test mode it reads an empty kdeglobals.)
            if (!e.id.isEmpty()) {
                QCOMPARE(strip->recolorsIcons(), e.id == ColorSchemes::MalachiteId);
            }
            if (qEnvironmentVariableIsSet("TITLESTRIP_SCREENSHOTS")) {
                QTest::qWait(50);
                m_window->grab(QRect(0, 0, m_window->width(), 120))
                    .save(qEnvironmentVariable("TITLESTRIP_SCREENSHOTS") + u'/' + (e.id.isEmpty() ? QStringLiteral("default") : e.id) + QStringLiteral(".png"));
            }
        }

        // The Quick Access Toolbar belongs to the workbook; the strip itself stays on the File view.
        auto *quickAccess = strip->findChild<QWidget *>(QStringLiteral("quickAccessToolbar"));
        QVERIFY(quickAccess->isVisible());
        auto *ribbonTabs = m_window->findChild<Ribbon *>()->findChild<QTabBar *>(QString(), Qt::FindDirectChildrenOnly);
        QTest::mouseClick(ribbonTabs, Qt::LeftButton, {}, ribbonTabs->tabRect(Ribbon::FileTab).center());
        auto *backstage = m_window->findChild<Backstage *>();
        QTRY_VERIFY(backstage->isVisible());
        QVERIFY(strip->isVisible());
        QVERIFY(!quickAccess->isVisible());
        QTest::keyClick(backstage, Qt::Key_Escape);
        QTRY_VERIFY(quickAccess->isVisible());
    }

    void restoreAndUnknownSchemes()
    {
        ColorSchemes *schemes = ColorSchemes::instance();
        schemes->activate(QString());
        KolumnSettings::setColorScheme(ColorSchemes::MalachiteId);
        schemes->restore();
        QCOMPARE(schemes->activeId(), ColorSchemes::MalachiteId);
        QCOMPARE(highlight(), QColor(30, 123, 52));

        // A scheme that was uninstalled since: follow the desktop.
        KolumnSettings::setColorScheme(QStringLiteral("NoSuchScheme"));
        schemes->restore();
        QCOMPARE(schemes->activeId(), QString());
        QCOMPARE(checkedId(), QString());
        QVERIFY(highlight() != QColor(30, 123, 52));
    }

    void cleanupTestCase()
    {
        ColorSchemes::instance()->activate(QString());
        delete m_window;
    }
};

QTEST_MAIN(ColorSchemeTest)

#include "colorschemetest.moc"
