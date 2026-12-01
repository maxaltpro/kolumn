/*
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "colorschemes.h"

#include "kolumnsettings.h"

#include <KActionMenu>
#include <KColorScheme>
#include <KColorSchemeManager>
#include <KColorSchemeModel>
#include <KLocalizedString>
#include <KSharedConfig>

#include <QActionGroup>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMenu>
#include <QPainter>
#include <QPixmap>
#include <QStandardPaths>
#include <QToolButton>

namespace
{

const QString MalachiteFile = QStringLiteral("kolumn/color-schemes/KolumnMalachite.colors");

// A swatch in the style of KColorSchemeModel's previews: window, button, view and selection colours.
QIcon previewIcon(const QString &path)
{
    const KSharedConfigPtr config = KSharedConfig::openConfig(path, KConfig::SimpleConfig);
    const QColor colors[] = {
        KColorScheme(QPalette::Active, KColorScheme::Window, config).background().color(),
        KColorScheme(QPalette::Active, KColorScheme::Button, config).background().color(),
        KColorScheme(QPalette::Active, KColorScheme::View, config).background().color(),
        KColorScheme(QPalette::Active, KColorScheme::Selection, config).background().color(),
    };
    QPixmap pixmap(16, 16);
    pixmap.fill(Qt::black);
    QPainter p(&pixmap);
    for (int i = 0; i < 4; ++i) {
        p.fillRect(1 + (i % 2) * 7, 1 + (i / 2) * 7, 7, 7, colors[i]);
    }
    return QIcon(pixmap);
}

} // namespace

ColorSchemes *ColorSchemes::instance()
{
    static auto *s_instance = new ColorSchemes;
    return s_instance;
}

ColorSchemes::ColorSchemes()
    : QObject(qApp)
{
    // Kolumn remembers the choice itself, because KColorSchemeManager doesn't know Malachite.
    KColorSchemeManager::instance()->setAutosaveChanges(false);
}

QString ColorSchemes::malachitePath()
{
    const QString installed = QStandardPaths::locate(QStandardPaths::GenericDataLocation, MalachiteFile);
    if (!installed.isEmpty()) {
        return installed;
    }
    // Not installed (running from the build directory, tests): the window manager reads the
    // scheme from a file, so put the built-in copy where it can.
    const QString extracted = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + u'/' + MalachiteFile;
    QFile resource(QStringLiteral(":/color-schemes/KolumnMalachite.colors"));
    if (!resource.open(QIODevice::ReadOnly)) {
        return {};
    }
    const QByteArray data = resource.readAll();
    QFile file(extracted);
    if (file.open(QIODevice::ReadOnly) && file.readAll() == data) {
        return extracted;
    }
    file.close();
    if (!QDir().mkpath(QFileInfo(extracted).absolutePath()) || !file.open(QIODevice::WriteOnly | QIODevice::Truncate) || file.write(data) != data.size()) {
        return {};
    }
    return extracted;
}

void ColorSchemes::restore()
{
    apply(KolumnSettings::colorScheme());
}

QString ColorSchemes::activeId() const
{
    return m_activeId;
}

void ColorSchemes::activate(const QString &id)
{
    apply(id);
    KolumnSettings::setColorScheme(m_activeId);
    KolumnSettings::self()->save();
}

void ColorSchemes::apply(const QString &id)
{
    KColorSchemeManager *manager = KColorSchemeManager::instance();
    QString path;
    if (id == MalachiteId) {
        path = malachitePath();
    }
    const bool known = id.isEmpty() || !path.isEmpty() || (id != MalachiteId && manager->indexForSchemeId(id).isValid());
    const QString effective = known ? id : QString();

    if (!path.isEmpty()) {
        // What KColorSchemeManager does for a scheme of its own. The property must be set before the
        // palette changes: the platform integration reads it on ApplicationPaletteChange.
        qApp->setProperty("KDE_COLOR_SCHEME_PATH", path);
        qApp->setPalette(KColorScheme::createApplicationPalette(KSharedConfig::openConfig(path, KConfig::SimpleConfig)));
    } else {
        manager->activateSchemeId(effective);
    }

    if (m_activeId != effective) {
        m_activeId = effective;
        Q_EMIT activeChanged(m_activeId);
    }
}

KActionMenu *ColorSchemes::createMenu(QObject *parent)
{
    // Same title and icon as KColorSchemeMenu in other KDE applications.
    auto *menu = new KActionMenu(QIcon::fromTheme(QStringLiteral("preferences-desktop-color")), i18nc("@action:inmenu", "&Window Color Scheme"), parent);
    menu->setPopupMode(QToolButton::InstantPopup);
    auto *group = new QActionGroup(menu);

    auto addScheme = [menu, group](const QString &id, const QString &name) {
        auto *action = new QAction(name, menu);
        action->setData(id);
        action->setCheckable(true);
        action->setActionGroup(group);
        menu->addAction(action);
        return action;
    };

    // "Default" (follow the desktop), Malachite, then the desktop's schemes.
    const QAbstractItemModel *model = KColorSchemeManager::instance()->model();
    QList<QPair<QAction *, QPersistentModelIndex>> lazyIcons;
    for (int row = 0; row < model->rowCount(); ++row) {
        const QModelIndex index = model->index(row, 0);
        const QString id = index.data(KColorSchemeModel::IdRole).toString();
        if (row == 0 && id.isEmpty()) {
            QAction *action = addScheme(QString(), index.data(KColorSchemeModel::NameRole).toString());
            lazyIcons.append({action, index});
            if (!malachitePath().isEmpty()) {
                QAction *malachite = addScheme(MalachiteId, i18nc("@item:inmenu Kolumn's own color scheme: light, with a green title bar", "Malachite"));
                malachite->setIcon(previewIcon(malachitePath()));
            }
            menu->addSeparator();
            continue;
        }
        lazyIcons.append({addScheme(id, index.data(KColorSchemeModel::NameRole).toString()), index});
    }

    // Previews are rendered on first use only, as KColorSchemeMenu does.
    connect(menu->menu(), &QMenu::aboutToShow, menu, [lazyIcons] {
        for (const auto &[action, index] : lazyIcons) {
            if (action->icon().isNull() && index.isValid()) {
                action->setIcon(index.data(KColorSchemeModel::IconRole).value<QIcon>());
            }
        }
    });

    auto syncChecked = [group](const QString &active) {
        for (QAction *action : group->actions()) {
            action->setChecked(action->data().toString() == active);
        }
    };
    syncChecked(m_activeId);
    connect(this, &ColorSchemes::activeChanged, group, syncChecked);
    connect(group, &QActionGroup::triggered, this, [this](QAction *action) {
        activate(action->data().toString());
    });
    return menu;
}
