/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "gui/backstage.h"
#include "gui/colorschemes.h"
#include "gui/mainwindow.h"
#include "gui/ribbon/ribbon.h"
#include "gui/sheetview.h"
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
#include <QStandardPaths>
#include <QTest>
#include <QToolButton>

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
        // File button and File view sidebar: the scheme's accent, never a colour of Kolumn's own.
        QToolButton *fileButton = m_window->findChild<Ribbon *>()->fileButton();
        QListWidget *sidebar = nullptr;
        for (auto *list : m_window->findChild<Backstage *>()->findChildren<QListWidget *>()) {
            if (list->accessibleName() == i18nc("@info:whatsthis accessible name", "File menu")) {
                sidebar = list;
            }
        }
        QVERIFY(sidebar);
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
            for (const auto group : {QPalette::Active, QPalette::Inactive}) {
                QCOMPARE(fileButton->palette().color(group, QPalette::Button), app.color(group, QPalette::Highlight));
                QCOMPARE(fileButton->palette().color(group, QPalette::ButtonText), app.color(group, QPalette::HighlightedText));
                QCOMPARE(sidebar->palette().color(group, QPalette::Base), app.color(group, QPalette::Highlight));
                QCOMPARE(sidebar->palette().color(group, QPalette::Text), app.color(group, QPalette::HighlightedText));
            }
            const bool green = fileButton->palette().color(QPalette::Active, QPalette::Button) == QColor(30, 123, 52);
            QCOMPARE(green, id == ColorSchemes::MalachiteId);
        }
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
