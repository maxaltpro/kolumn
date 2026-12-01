/*
 * SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "gui/colorschemes.h"
#include "gui/mainwindow.h"
#include "kolumn_version.h"
#include "kolumnsettings.h"

#include <KAboutData>
#include <KCrash>
#include <KDBusService>
#include <KIconTheme>
#include <KLocalizedString>
#include <KStyleManager>

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QIcon>
#include <QUrl>

namespace
{
void openFiles(const QStringList &files, const QString &workingDirectory, bool startScreen)
{
    if (files.isEmpty()) {
        auto *window = new MainWindow;
        window->newDocument();
        window->show();
        if (startScreen && KolumnSettings::showStartScreen()) {
            window->showStartScreen();
        }
        return;
    }
    MainWindow *window = nullptr;
    for (const QString &file : files) {
        const QUrl url = QUrl::fromUserInput(file, workingDirectory, QUrl::AssumeLocalFile);
        if (!window) {
            window = new MainWindow;
            window->newDocument();
            window->show();
        }
        window->openUrl(url);
    }
}
}

int main(int argc, char *argv[])
{
    // Use the platform's icon theme and style also outside Plasma (no-ops on Plasma).
    KIconTheme::initTheme();
    QApplication app(argc, argv);
    KStyleManager::initStyle();
    KLocalizedString::setApplicationDomain("kolumn");

    KAboutData about(QStringLiteral("kolumn"),
                     i18nc("@title application name", "Kolumn"),
                     QStringLiteral(KOLUMN_VERSION_STRING),
                     i18nc("@info", "Spreadsheets for KDE Plasma"),
                     KAboutLicense::GPL_V3,
                     i18nc("@info:credit", "© 2026 Maxim Altoukhov"));
    about.addAuthor(i18nc("@info:credit", "Maxim Altoukhov"), i18nc("@info:credit", "Author and maintainer"), QStringLiteral("dev@maxalt.pro"));
    about.setHomepage(QStringLiteral("https://github.com/maxaltpro/kolumn"));
    // Not a KDE project: KAboutData would otherwise send bug reports to bugs.kde.org.
    about.setBugAddress("https://github.com/maxaltpro/kolumn/issues");
    about.setOrganizationDomain("maxalt.pro");
    about.setDesktopFileName(QStringLiteral("pro.maxalt.kolumn"));
    about.setProgramLogo(QIcon::fromTheme(QStringLiteral("pro.maxalt.kolumn")));
    about.setOtherText(i18nc("@info",
                             "Kolumn reads and writes Excel Workbooks (.xlsx) and OpenDocument Spreadsheets (.ods). "
                             "Excel is a trademark of Microsoft Corporation; Kolumn is not affiliated with Microsoft."));
    KAboutData::setApplicationData(about);
    // Theme-provided application icon, so icon themes can restyle it.
    QApplication::setWindowIcon(QIcon::fromTheme(QStringLiteral("pro.maxalt.kolumn")));

    KCrash::initialize();

    QCommandLineParser parser;
    about.setupCommandLine(&parser);
    parser.addPositionalArgument(QStringLiteral("files"), i18nc("@info:shell", "Workbooks to open"), QStringLiteral("[files…]"));
    parser.process(app);
    about.processCommandLine(&parser);

    // One process for all windows, like Microsoft Excel; launching again opens files here.
    KDBusService service(KDBusService::Unique);
    QObject::connect(&service, &KDBusService::activateRequested, &app, [&parser](const QStringList &arguments, const QString &workingDirectory) {
        if (arguments.isEmpty()) {
            return;
        }
        parser.parse(arguments);
        openFiles(parser.positionalArguments(), workingDirectory, false);
    });

    ColorSchemes::instance()->restore();

    if (app.isSessionRestored()) {
        kRestoreMainWindows<MainWindow>();
    } else {
        openFiles(parser.positionalArguments(), QDir::currentPath(), true);
    }
    if (!MainWindow::windows().isEmpty()) {
        MainWindow::windows().first()->offerRecovery();
    }
    return app.exec();
}
