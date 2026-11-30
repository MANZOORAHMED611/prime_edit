# Vendored Scintilla (with its own Qt layer, not QScintilla) and Lexilla, built
# as static libraries (spec 2026-11-28-scintilla-migration.md, section 3.9).
# Upstream ships only qmake .pro files; this mirrors
# scintilla/qt/ScintillaEdit/ScintillaEdit.pro and lexilla/src/Lexilla.pro, as
# the spike's CMakeLists.txt did. Pin and policy: third_party/SCINTILLA_PIN.
#
# Defines: scintilla_qt, lexilla. Expects QT_VERSION_MAJOR to be set.

set(SCINTILLA_DIR ${PROJECT_SOURCE_DIR}/third_party/scintilla)
set(LEXILLA_DIR ${PROJECT_SOURCE_DIR}/third_party/lexilla)

# ScintillaEditBase uses QTextCodec, which Qt 6 moved to Core5Compat. With the
# code page fixed at UTF-8 none of those sites runs, but all of them link.
set(SCINTILLA_QT_LIBS Qt${QT_VERSION_MAJOR}::Widgets)
if(QT_VERSION_MAJOR EQUAL 6)
    find_package(Qt6 REQUIRED COMPONENTS Core5Compat)
    list(APPEND SCINTILLA_QT_LIBS Qt6::Core5Compat)
endif()

# ---- Scintilla core + Qt layer --------------------------------------------
file(GLOB SCINTILLA_CORE_SOURCES CONFIGURE_DEPENDS "${SCINTILLA_DIR}/src/*.cxx")
set(SCINTILLA_QT_DIR ${SCINTILLA_DIR}/qt)
add_library(scintilla_qt STATIC
    ${SCINTILLA_CORE_SOURCES}
    ${SCINTILLA_QT_DIR}/ScintillaEditBase/PlatQt.cpp
    ${SCINTILLA_QT_DIR}/ScintillaEditBase/ScintillaQt.cpp
    ${SCINTILLA_QT_DIR}/ScintillaEditBase/ScintillaEditBase.cpp
    ${SCINTILLA_QT_DIR}/ScintillaEditBase/ScintillaEditBase.h
    ${SCINTILLA_QT_DIR}/ScintillaEditBase/ScintillaQt.h
    ${SCINTILLA_QT_DIR}/ScintillaEdit/ScintillaEdit.cpp
    ${SCINTILLA_QT_DIR}/ScintillaEdit/ScintillaEdit.h
    ${SCINTILLA_QT_DIR}/ScintillaEdit/ScintillaDocument.cpp
    ${SCINTILLA_QT_DIR}/ScintillaEdit/ScintillaDocument.h)
# SYSTEM: warnings inside these headers are not reported where src/ includes them.
target_include_directories(scintilla_qt SYSTEM PUBLIC
    ${SCINTILLA_DIR}/include
    ${SCINTILLA_DIR}/src
    ${SCINTILLA_QT_DIR}/ScintillaEditBase
    ${SCINTILLA_QT_DIR}/ScintillaEdit)
target_compile_definitions(scintilla_qt PUBLIC SCINTILLA_QT=1 PRIVATE MAKING_LIBRARY=1)
# Upstream code is not ours to fix (only the recorded patches listed in
# third_party/SCINTILLA_PIN): silence its warnings, on its own sources only.
target_compile_options(scintilla_qt PRIVATE -w)
target_link_libraries(scintilla_qt PUBLIC ${SCINTILLA_QT_LIBS})

# ---- Lexilla (all lexers, linked statically; CreateLexer called directly) --
file(GLOB LEXILLA_SOURCES CONFIGURE_DEPENDS
    "${LEXILLA_DIR}/lexlib/*.cxx"
    "${LEXILLA_DIR}/lexers/*.cxx"
    "${LEXILLA_DIR}/src/Lexilla.cxx")
add_library(lexilla STATIC ${LEXILLA_SOURCES})
target_include_directories(lexilla SYSTEM PUBLIC ${LEXILLA_DIR}/include)
target_include_directories(lexilla PRIVATE ${LEXILLA_DIR}/lexlib ${SCINTILLA_DIR}/include)
target_compile_options(lexilla PRIVATE -w)
