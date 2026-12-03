cmake_minimum_required(VERSION 3.16)
project(PrimeEdit VERSION 1.2.3 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

# Find Qt - prefer Qt6, fall back to Qt5
find_package(Qt6 QUIET COMPONENTS
    Core
    Gui
    Widgets
    PrintSupport
    Network
    Svg
    Concurrent
)

if(NOT Qt6_FOUND)
    # QUIET hides why Qt6 failed (e.g. missing libgl-dev), and the Qt5 error
    # that follows is misleading, so surface the real reason first.
    message(STATUS "Qt6 not usable: ${Qt6_NOT_FOUND_MESSAGE}")
    message(STATUS "Trying Qt5...")
    find_package(Qt5 REQUIRED COMPONENTS
        Core
        Gui
        Widgets
        PrintSupport
        Network
        Svg
        Concurrent
    )
    set(QT_VERSION_MAJOR 5)
else()
    set(QT_VERSION_MAJOR 6)
endif()

# Vendored editor component: scintilla_qt and lexilla (third_party/).
include(cmake/Scintilla.cmake)

# Define source files
set(CORE_SOURCES
    src/core/document.cpp
    src/core/document_edit.cpp
    src/core/document_load.cpp
    src/core/filemetadata.cpp
    src/core/textbuffer.cpp
    src/core/utf8scan.cpp
    src/core/documentmanager.cpp
    src/core/fileops.cpp
    src/core/encoding.cpp
    src/core/session.cpp
    src/core/session_drafts.cpp
    src/core/session_folder.cpp
    src/core/macrorecorder.cpp
    src/core/lspclient.cpp
    src/core/lspclient_documents.cpp
    src/core/lspclient_lifecycle.cpp
    src/core/lspchangetracker.cpp
    src/core/lspmanager.cpp
    src/core/pluginmanager.cpp
    src/core/pluginmanager_broadcast.cpp
    src/core/remoteconnection.cpp
    src/core/remotefilestore.cpp
    src/core/largefile.cpp
    src/core/searchengine.cpp
    src/core/searchengine_files.cpp
    src/core/charsetdetector.cpp
    src/core/gitgutter.cpp
    src/core/gitsafe.cpp
    src/core/gitstatusreader.cpp
    src/core/llmevaluator.cpp
    src/core/textcodec.cpp
    src/core/singleinstance.cpp
    src/core/texttransforms.cpp
    src/core/texttransforms_case.cpp
    src/core/texttransforms_sort.cpp
    src/core/texttransforms_comment.cpp
    src/core/codectransforms.cpp
    src/core/texttransforms_lines.cpp
    src/core/charactersets.cpp
    src/core/commandline.cpp
)

set(UI_SOURCES
    src/ui/mainwindow.cpp
    src/ui/mainwindow_extended.cpp
    src/ui/mainwindow_remote.cpp
    src/ui/mainwindow_views.cpp
    src/ui/mainwindow_tabs.cpp
    src/ui/mainwindow_npp.cpp
    src/ui/mainwindow_npp_format.cpp
    src/ui/mainwindow_npp_tools.cpp
    src/ui/mainwindow_npp_search.cpp
    src/ui/mainwindow_npp_find.cpp
    src/ui/mainwindow_npp_view.cpp
    src/ui/mainwindow_files.cpp
    src/ui/mainwindow_session.cpp
    src/ui/mainwindow_edit.cpp
    src/ui/mainwindow_menus.cpp
    src/ui/mainwindow_menus_tools.cpp
    src/ui/mainwindow_panes.cpp
    src/ui/mainwindow_plugins.cpp
    src/ui/mainwindow_encoding.cpp
    src/ui/mainwindow_eval.cpp
    src/ui/mainwindow_git.cpp
    src/ui/tabwidget.cpp
    src/ui/tabbar_preview.cpp
    src/ui/editor.cpp
    src/ui/editor_transforms.cpp
    src/ui/editor_facade.cpp
    src/ui/editor_print.cpp
    src/ui/editor_events.cpp
    src/ui/editor_margins.cpp
    src/ui/editor_search.cpp
    src/ui/editor_lineops.cpp
    src/ui/editor_completion.cpp
    src/ui/statusbar.cpp
    src/ui/searchdialog.cpp
    src/ui/searchresultspanel.cpp
    src/ui/incrementalsearchbar.cpp
    src/ui/preferencesdialog.cpp
    src/ui/fileexplorer.cpp
    src/ui/fileexplorer_menu.cpp
    src/ui/mainwindow_folder.cpp
    src/ui/mainwindow_preview.cpp
    src/ui/mainwindow_fileops.cpp
    src/ui/mainwindow_missing.cpp
    src/ui/commandpalette.cpp
    src/ui/gitstatusdelegate.cpp
    src/ui/terminalwidget.cpp
    src/ui/completionpopup.cpp
    src/ui/theme.cpp
    src/ui/theme_presets.cpp
    src/ui/themeeditor.cpp
    src/ui/themeeditor_colorbutton.cpp
    src/ui/markdownpreview.cpp
    src/ui/markdownmode.cpp
    src/ui/markdownoutline.cpp
    src/ui/remoteconnectiondialog.cpp
    src/ui/gitcommitdialog.cpp
    src/ui/toolbarmanager.cpp
    src/ui/columneditor.cpp
    src/ui/notificationbar.cpp
    src/ui/functionlist.cpp
    src/ui/macrodialog.cpp
    src/ui/documentmap.cpp
    src/ui/lspbridge.cpp
    src/ui/lspbridge_rename.cpp
    src/ui/lspbridge_trust.cpp
    src/ui/evalresultwidget.cpp
    src/ui/endpointconfigdialog.cpp
    src/ui/plugindialog.cpp
)

set(SYNTAX_SOURCES
    src/syntax/jsonrulelexer.cpp
    src/syntax/jsonrules.cpp
    src/syntax/lexercatalog.cpp
    src/syntax/themestylemap.cpp
    src/syntax/themestyletables.cpp
    src/syntax/languagemanager.cpp
)

set(UTILS_SOURCES
    src/utils/fileutils.cpp
    src/utils/settings.cpp
)

set(HEADERS
    src/core/document.h
    src/core/filemetadata.h
    src/core/textbuffer.h
    src/core/utf8scan.h
    src/core/documentmanager.h
    src/core/fileops.h
    src/core/encoding.h
    src/core/session.h
    src/core/macrorecorder.h
    src/core/lspclient.h
    src/core/lspchangetracker.h
    src/core/lspmanager.h
    src/core/plugininterface.h
    src/core/pluginmanager.h
    src/core/remoteconnection.h
    src/core/remotefilestore.h
    src/core/largefile.h
    src/core/searchengine.h
    src/core/charsetdetector.h
    src/core/gitgutter.h
    src/core/gitsafe.h
    src/core/gitstatusreader.h
    src/core/llmevaluator.h
    src/core/singleinstance.h
    src/core/texttransforms.h
    src/core/texttransforms_p.h
    src/core/codectransforms.h
    src/core/charactersets.h
    src/core/commandline.h
    src/core/openoptions.h
    src/ui/transformscope.h
    src/ui/mainwindow.h
    src/ui/mainwindow_actions.h
    src/ui/mainwindow_eval.h
    src/ui/mainwindow_remote.h
    src/ui/tabwidget.h
    src/ui/editor.h
    src/ui/editorids.h
    src/ui/statusbar.h
    src/ui/searchdialog.h
    src/ui/searchresultspanel.h
    src/ui/incrementalsearchbar.h
    src/ui/preferencesdialog.h
    src/ui/fileexplorer.h
    src/ui/commandpalette.h
    src/ui/gitstatusdelegate.h
    src/ui/terminalwidget.h
    src/ui/completionpopup.h
    src/ui/theme.h
    src/ui/themeeditor.h
    src/ui/markdownpreview.h
    src/ui/markdownmode.h
    src/ui/markdownoutline.h
    src/ui/remoteconnectiondialog.h
    src/ui/gitcommitdialog.h
    src/ui/toolbarmanager.h
    src/ui/columneditor.h
    src/ui/notificationbar.h
    src/ui/untrustedtext.h
    src/ui/functionlist.h
    src/ui/macrodialog.h
    src/ui/documentmap.h
    src/ui/lspbridge.h
    src/ui/evalresultwidget.h
    src/ui/endpointconfigdialog.h
    src/ui/plugindialog.h
    src/syntax/jsonrulelexer.h
    src/syntax/jsonrules.h
    src/syntax/lexercatalog.h
    src/syntax/themestylemap.h
    src/syntax/themestyletables.h
    src/syntax/languagemanager.h
    src/utils/fileutils.h
    src/utils/settings.h
)

# Resources
set(RESOURCES
    resources/resources.qrc
)

# Everything except main.cpp lives in an object library so the app and the
# test executables compile from one source list (they had drifted apart).
# OBJECT, not STATIC: the compiled-in resources.qrc registers itself via a
# static initializer that a static archive would drop at link time.
add_library(prime-edit-core OBJECT
    ${CORE_SOURCES}
    ${UI_SOURCES}
    ${SYNTAX_SOURCES}
    ${UTILS_SOURCES}
    ${HEADERS}
    ${RESOURCES}
)

target_include_directories(prime-edit-core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(prime-edit-core PUBLIC
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::PrintSupport
    Qt${QT_VERSION_MAJOR}::Network
    Qt${QT_VERSION_MAJOR}::Svg
    Qt${QT_VERSION_MAJOR}::Concurrent
    scintilla_qt
    lexilla
)

# Timing assertions run only in non-sanitizer Release builds (spec
# 2026-11-28-scintilla-migration.md, section 5.2 rule 4): sanitizers and Debug
# distort time. Elsewhere the timing cases print their measurements and assert
# nothing about time; their functional assertions still run. Spec change SC8
# (amendment A6): the same gate holds S4 case 8's 1 MiB peak-RSS assert
# (test_s4_views largeViewSelectAllAllocatesNothing); without it the case
# asserts only < 32 MiB, because ASan's quarantine counts freed paint memory.
if(CMAKE_BUILD_TYPE STREQUAL "Release" AND NOT CMAKE_CXX_FLAGS MATCHES "-fsanitize")
    target_compile_definitions(prime-edit-core PUBLIC PRIMEEDIT_TIMING_ASSERTS=1)
endif()

# ICU is required: TextCodec converts legacy encodings through ucnv (libicuuc);
# CharsetDetector uses its statistical charset detector (libicui18n, B4).
# A silent fallback when ICU is missing is how the encoding corruption shipped.
find_package(ICU 70 REQUIRED COMPONENTS uc i18n data)
target_link_libraries(prime-edit-core PUBLIC ICU::uc ICU::i18n ICU::data)

add_executable(prime-edit src/main.cpp)
set_target_properties(prime-edit PROPERTIES OUTPUT_NAME "PrimeEdit")
target_link_libraries(prime-edit PRIVATE prime-edit-core)
# The version shown by --version comes from project(); dpkg must see an upgrade.
target_compile_definitions(prime-edit PRIVATE PRIMEEDIT_VERSION="${PROJECT_VERSION}")

option(PRIMEEDIT_BUILD_TESTS "Build the test suites (run with ctest)" ON)
if(PRIMEEDIT_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

# Install rules
install(TARGETS prime-edit
    RUNTIME DESTINATION bin
)

install(FILES resources/prime-edit.desktop
    DESTINATION share/applications
)

install(FILES resources/icons/prime_edit_icon.png
    DESTINATION share/icons/hicolor/256x256/apps
    RENAME prime-edit.png
)

# The vendored libraries' HPND licences require their notices to ship.
install(FILES third_party/scintilla/License.txt
    DESTINATION share/doc/prime-edit
    RENAME scintilla-License.txt
)

install(FILES third_party/lexilla/License.txt
    DESTINATION share/doc/prime-edit
    RENAME lexilla-License.txt
)

# Opt-in only. The user-level .desktop shares its ID with the packaged
# launcher (/usr/share/applications/prime-edit.desktop) and shadows it, so a
# dev build installed by default hijacks the installed app's dock entry.
option(PRIMEEDIT_INSTALL_DEV_LAUNCHER "Install icon + .desktop into ~/.local/share after build" OFF)

if(PRIMEEDIT_INSTALL_DEV_LAUNCHER)
# Post-build: install icon + desktop file for dev use
add_custom_command(TARGET prime-edit POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_SOURCE_DIR}/resources/icons/prime_edit_icon.png
        $<TARGET_FILE_DIR:prime-edit>/prime-edit.png
    COMMAND ${CMAKE_COMMAND} -E make_directory
        $ENV{HOME}/.local/share/icons/hicolor/256x256/apps
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_SOURCE_DIR}/resources/icons/prime_edit_icon.png
        $ENV{HOME}/.local/share/icons/hicolor/256x256/apps/prime-edit.png
    COMMAND ${CMAKE_COMMAND} -E make_directory
        $ENV{HOME}/.local/share/applications
    COMMENT "Installing PrimeEdit icon and launcher"
)

# Generate desktop file with absolute paths for dev builds
file(GENERATE OUTPUT ${CMAKE_BINARY_DIR}/prime-edit.desktop CONTENT
"[Desktop Entry]
Name=PrimeEdit
Comment=A fast native text editor for Linux
GenericName=Text Editor
Exec=$<TARGET_FILE:prime-edit> %F
Icon=$ENV{HOME}/.local/share/icons/hicolor/256x256/apps/prime-edit.png
Terminal=false
Type=Application
Categories=Utility;TextEditor;Development;
StartupWMClass=PrimeEdit
MimeType=text/plain;text/x-csrc;text/x-c++src;text/x-chdr;text/x-c++hdr;text/x-java;text/x-python;text/x-shellscript;text/x-script.python;text/x-ruby;text/x-perl;text/x-lua;text/x-go;text/x-rustsrc;text/javascript;application/javascript;application/x-javascript;text/typescript;text/x-typescript;text/html;text/css;text/xml;application/xml;application/json;application/x-yaml;text/x-yaml;text/markdown;text/x-markdown;text/x-cmake;text/x-makefile;text/x-sql;text/x-diff;text/x-patch;text/x-log;text/x-ini;text/x-toml;application/toml;text/x-dockerfile;text/csv;text/tab-separated-values;
"
)

# Copy desktop file to user applications dir after build
add_custom_command(TARGET prime-edit POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_BINARY_DIR}/prime-edit.desktop
        $ENV{HOME}/.local/share/applications/prime-edit.desktop
    COMMENT "Installing PrimeEdit desktop launcher"
)
endif()
