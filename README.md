<!--
    SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
    SPDX-License-Identifier: CC0-1.0
-->

# Kolumn

> [!WARNING]
> Kolumn is at an early stage: expect bugs, crashes and missing features, and
> don't rely on it for important work yet. The most helpful contributions right
> now are trying it out, [reporting bugs](https://github.com/maxaltpro/kolumn/issues)
> and asking questions.

Kolumn is a spreadsheet application for KDE Plasma that opens and saves Microsoft
Excel (`.xlsx`) and OpenDocument (`.ods`) files. It looks and works like Microsoft
Excel, so it's easy to pick up if you're coming from Windows. It exists because
Plasma has no spreadsheet that truly belongs there: KDE's own Calligra Sheets
sees little development, and LibreOffice, even with its KDE look, still doesn't
feel like the rest of your desktop.

The name: *column* spelled the KDE way (and the Swedish word for it).

![Kolumn with a sales report open, in the Malachite color scheme: a green title bar with the Quick Access Toolbar and Search box under it, the ribbon, and the grid](doc/screenshots/malachite.png)

## At home on Plasma

- Follows your color scheme, accent color, fonts, icons and widget style,
  light or dark. Settings ▸ Window Color Scheme sets a different scheme for
  Kolumn alone, including Malachite: a light scheme with a green title bar,
  Kolumn's take on Microsoft Excel's
  ["Colorful" theme](https://support.microsoft.com/office/change-the-look-and-feel-of-microsoft-365-63e65e1c-08d4-4dea-820e-335f54672310).
- Opens and saves files on any location Dolphin can reach (network shares,
  SFTP, cloud storage), with progress shown in Plasma.
- Workbooks you open show up in Plasma's recent documents.
- Uses Plasma's notifications, and offers an optional system tray icon.
- Every keyboard shortcut can be changed, and Alt+Q searches all commands.
- Opening a file while Kolumn is running opens it in the running instance.
  Windows come back after logging out and in again.
- Spell checking uses your system dictionaries.
- Crashes are reported through Plasma's crash reporter.
- The handbook opens in KDE's Help Center.
- Icon themes can restyle the application icon.

## Building

On KDE neon / Ubuntu 24.04:

```sh
sudo apt install build-essential cmake ninja-build git clang-format \
    extra-cmake-modules qt6-base-dev qt6-svg-dev \
    kf6-karchive-dev kf6-kcolorscheme-dev kf6-kconfig-dev kf6-kconfigwidgets-dev \
    kf6-kcoreaddons-dev kf6-kcrash-dev kf6-kdbusaddons-dev kf6-kguiaddons-dev \
    kf6-ki18n-dev kf6-kiconthemes-dev kf6-kio-dev kf6-knotifications-dev \
    kf6-kstatusnotifieritem-dev kf6-kwidgetsaddons-dev \
    kf6-kxmlgui-dev kf6-sonnet-dev kf6-kdoctools-dev

cmake -B build -G Ninja -DCMAKE_INSTALL_PREFIX=$HOME/.local
cmake --build build
ctest --test-dir build --output-on-failure
cmake --install build
```

Contributing: see [CONTRIBUTING.md](CONTRIBUTING.md).

## License

Kolumn is free software under the GPL 3.0 or later. Some files that aren't
program code use other licenses, such as the icon (derived from Breeze), the
handbook and the build scripts. Each file states its license in its header, and
the full license texts are in [`LICENSES/`](LICENSES/).

## Trademarks

Microsoft, Excel and Windows are trademarks of the Microsoft group of companies.
Kolumn is an independent project and is not affiliated with or endorsed by
Microsoft or KDE e.V.
