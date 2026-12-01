<!--
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: CC0-1.0
-->

# Kolumn

Kolumn is a spreadsheet application for KDE Plasma. It reads and writes
Excel workbooks (`.xlsx`) and OpenDocument spreadsheets (`.ods`), and its
ribbon, keyboard shortcuts and behaviour follow Microsoft Excel closely so it
can be used as a drop-in replacement.

The name: *column* spelled the KDE way (and the Swedish word for it).

## Desktop integration

Kolumn is built on Qt 6 Widgets and KDE Frameworks 6 and uses them wherever
possible instead of custom code:

| Feature | Provided by |
|---|---|
| Fonts, colours, icons, widget style | Plasma platform theme, `QIcon::fromTheme`, KIconThemes, KGuiAddons (`KColorUtils`) |
| Configurable shortcuts, command search (Alt+Q) | KXmlGui (`KActionCollection`, `KShortcutsDialog`), `KCommandBar` |
| Standard actions (Open, Save, Undo, Zoom…) | `KStandardAction` |
| Open/Save on any location, progress in Plasma | KIO, `KRecentDocument` |
| Notifications | KNotifications (`kolumn.notifyrc`) |
| System tray icon (opt-in, per the HIG) | KStatusNotifierItem |
| Settings | KConfig/KConfigXT, `KConfigDialog` |
| Symbol picker, colour and font choosers | `KCharSelect`, `KColorButton`, `KFontChooser` (KWidgetsAddons) |
| Spell checking | Sonnet (optional) |
| ZIP containers of `.xlsx`/`.ods` | KArchive |
| Single instance, crash handling, session restore | KDBusAddons, KCrash, `KMainWindow` |
| Handbook | KDocTools |

The application icon is installed as `pro.maxalt.kolumn` into the hicolor
fallback theme and always loaded through the icon theme, so custom icon
themes can replace it.

## Building

On KDE neon / Ubuntu 24.04:

```sh
sudo apt install build-essential cmake ninja-build git clang-format \
    extra-cmake-modules qt6-base-dev qt6-svg-dev \
    kf6-karchive-dev kf6-kconfig-dev kf6-kconfigwidgets-dev \
    kf6-kcoreaddons-dev kf6-kcrash-dev kf6-kdbusaddons-dev kf6-kguiaddons-dev \
    kf6-ki18n-dev kf6-kiconthemes-dev kf6-kio-dev kf6-knotifications-dev \
    kf6-kstatusnotifieritem-dev kf6-kwidgetsaddons-dev \
    kf6-kxmlgui-dev kf6-sonnet-dev kf6-kdoctools-dev

cmake -B build -G Ninja -DCMAKE_INSTALL_PREFIX=$HOME/.local
cmake --build build
ctest --test-dir build --output-on-failure
cmake --install build
```

## Source layout

Follows the conventions of KDE applications such as Dolphin, Ark and
KDE Partition Manager (lowercase file names, one class per file, KConfigXT,
ECM, `kde_clang_format`, REUSE licensing):

```
src/core/          document model, formula engine, number formats (no widgets)
src/core/formula/  tokenizer, parser, evaluator, function library
src/io/            .xlsx and .ods readers and writers
src/gui/           main window, sheet view, formula bar, backstage, printing
src/gui/ribbon/    the Office-style ribbon
src/gui/dialogs/   Format Cells, Insert Function, Paste Special, Options
autotests/         unit and round-trip tests
icons/             application icon
doc/               handbook
```

## Coding style

KDE Frameworks coding style, enforced with clang-format through ECM:
`cmake --build build --target clang-format`. A git pre-commit hook is
installed by CMake.

## License

GPL-3.0-or-later. See `LICENSES/` and the SPDX headers in each file.
