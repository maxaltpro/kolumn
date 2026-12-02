# SPDX-FileCopyrightText: 2026 Maxim Altoukhov <dev@maxalt.pro>
# SPDX-License-Identifier: BSD-2-Clause

set(HAVE_SONNET ${KF6Sonnet_FOUND})
configure_file(config-kolumn.h.cmake ${CMAKE_CURRENT_BINARY_DIR}/config-kolumn.h)

# ---- kolumncore: document model, formula engine and file formats (no widgets) ----

add_library(kolumncore STATIC)

target_sources(kolumncore PRIVATE
    core/autofilter.cpp
    core/autofilter.h
    core/cell.h
    core/cellformat.cpp
    core/cellformat.h
    core/cellreference.cpp
    core/cellreference.h
    core/inputparser.cpp
    core/inputparser.h
    core/numberformat.cpp
    core/numberformat.h
    core/search.cpp
    core/search.h
    core/sheet.cpp
    core/sheet.h
    core/value.cpp
    core/value.h
    core/workbook.cpp
    core/workbook.h
    core/formula/evaluator.cpp
    core/formula/evaluator.h
    core/formula/functions.cpp
    core/formula/parser.cpp
    core/formula/parser.h
    core/formula/tokenizer.cpp
    core/formula/tokenizer.h

    io/documentio.cpp
    io/documentio.h
    io/formulaconverter.cpp
    io/formulaconverter.h
    io/odsreader.cpp
    io/odsreader.h
    io/odswriter.cpp
    io/odswriter.h
    io/package.cpp
    io/package.h
    io/xlsxreader.cpp
    io/xlsxreader.h
    io/xlsxwriter.cpp
    io/xlsxwriter.h
    io/xmlhelpers.h
)

ecm_qt_declare_logging_category(kolumncore
    HEADER kolumn_core_debug.h
    IDENTIFIER KOLUMN_CORE_LOG
    CATEGORY_NAME pro.maxalt.kolumn.core
    DESCRIPTION "Kolumn (document model and file formats)"
    EXPORT KOLUMN
)

target_include_directories(kolumncore PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_BINARY_DIR}
)

target_link_libraries(kolumncore PUBLIC
    Qt6::Core
    Qt6::Gui
    KF6::Archive
    KF6::I18n
    ZLIB::ZLIB
)

# ---- kolumn: the application ----

add_library(kolumngui STATIC)

target_sources(kolumngui PRIVATE
    gui/accessibilitychecker.cpp
    gui/accessibilitychecker.h
    gui/backstage.cpp
    gui/backstage.h
    gui/branding.h
    gui/celldelegate.cpp
    gui/celldelegate.h
    gui/cellpainter.cpp
    gui/cellpainter.h
    gui/clipboard.cpp
    gui/colorschemes.cpp
    gui/colorschemes.h
    gui/clipboard.h
    gui/document.cpp
    gui/document.h
    gui/filterpopup.cpp
    gui/filterpopup.h
    gui/formulabar.cpp
    gui/formulabar.h
    gui/formulahint.cpp
    gui/formulahint.h
    gui/frozenview.cpp
    gui/frozenview.h
    gui/mainwindow.cpp
    gui/mainwindow.h
    gui/mainwindowactions.cpp
    gui/mainwindowcommands.cpp
    gui/sheetmodel.cpp
    gui/sheetmodel.h
    gui/sheetprinter.cpp
    gui/sheetprinter.h
    gui/sheettabbar.cpp
    gui/sheettabbar.h
    gui/sheetview.cpp
    gui/sheetview.h
    gui/statusbar.cpp
    gui/statusbar.h
    gui/titlestrip.cpp
    gui/titlestrip.h
    gui/trayicon.cpp
    gui/trayicon.h
    gui/welcomeview.cpp
    gui/welcomeview.h

    gui/dialogs/customfilterdialog.cpp
    gui/dialogs/customfilterdialog.h
    gui/dialogs/findreplacedialog.cpp
    gui/dialogs/findreplacedialog.h
    gui/dialogs/formatcellsdialog.cpp
    gui/dialogs/formatcellsdialog.h
    gui/dialogs/insertfunctiondialog.cpp
    gui/dialogs/insertfunctiondialog.h
    gui/dialogs/pastespecialdialog.cpp
    gui/dialogs/pastespecialdialog.h
    gui/dialogs/settingsdialog.cpp
    gui/dialogs/sortdialog.cpp
    gui/dialogs/sortdialog.h
    gui/dialogs/settingsdialog.h

    gui/ribbon/colorbutton.cpp
    gui/ribbon/colorbutton.h
    gui/ribbon/ribbon.cpp
    gui/ribbon/ribbon.h
    gui/ribbon/ribbongroup.cpp
    gui/ribbon/ribbongroup.h
)

kconfig_add_kcfg_files(kolumngui kolumnsettings.kcfgc)

# Built in as well, for running uninstalled (see ColorSchemes::malachitePath()).
qt_add_resources(kolumngui colorschemes
    PREFIX /color-schemes
    BASE colorschemes
    FILES colorschemes/KolumnMalachite.colors
)

ecm_qt_declare_logging_category(kolumngui
    HEADER kolumn_debug.h
    IDENTIFIER KOLUMN_LOG
    CATEGORY_NAME pro.maxalt.kolumn
    DESCRIPTION "Kolumn"
    EXPORT KOLUMN
)

target_include_directories(kolumngui PUBLIC ${CMAKE_CURRENT_BINARY_DIR})

target_link_libraries(kolumngui PUBLIC
    kolumncore
    Qt6::Widgets
    Qt6::PrintSupport
    KF6::ColorScheme
    KF6::ConfigCore
    KF6::ConfigGui
    KF6::ConfigWidgets
    KF6::CoreAddons
    KF6::Crash
    KF6::DBusAddons
    KF6::GuiAddons
    KF6::I18n
    KF6::IconThemes
    KF6::KIOCore
    KF6::KIOGui
    KF6::Notifications
    KF6::StatusNotifierItem
    KF6::WidgetsAddons
    KF6::XmlGui
)

if (KF6Sonnet_FOUND)
    target_link_libraries(kolumngui PUBLIC KF6::SonnetCore KF6::SonnetUi)
endif()

add_executable(kolumn main.cpp)
target_link_libraries(kolumn PRIVATE kolumngui)

install(TARGETS kolumn ${KDE_INSTALL_TARGETS_DEFAULT_ARGS})
install(PROGRAMS pro.maxalt.kolumn.desktop DESTINATION ${KDE_INSTALL_APPDIR})
install(FILES pro.maxalt.kolumn.metainfo.xml DESTINATION ${KDE_INSTALL_METAINFODIR})
install(FILES kolumn.notifyrc DESTINATION ${KDE_INSTALL_KNOTIFYRCDIR})
install(FILES kolumnsettings.kcfg DESTINATION ${KDE_INSTALL_KCFGDIR})
install(FILES colorschemes/KolumnMalachite.colors DESTINATION ${KDE_INSTALL_DATADIR}/kolumn/color-schemes)
