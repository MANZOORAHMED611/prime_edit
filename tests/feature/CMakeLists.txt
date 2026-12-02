find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Test)

add_executable(tst_markdown tst_markdown.cpp)
target_include_directories(tst_markdown PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../validation)
target_link_libraries(tst_markdown PRIVATE prime-edit-core Qt${QT_VERSION_MAJOR}::Test)
add_test(NAME tst_markdown COMMAND tst_markdown)
# TMPDIR inside the test HOME, as tests/regression has it (folder pane Stage 2
# spec, section 6): no temporary file of a test lands in the developer's /tmp.
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/home/tmp)
execute_process(COMMAND chmod 700 ${CMAKE_CURRENT_BINARY_DIR}/home/tmp)
set_tests_properties(tst_markdown PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;HOME=${CMAKE_CURRENT_BINARY_DIR}/home;XDG_CONFIG_HOME=${CMAKE_CURRENT_BINARY_DIR}/home/.config;XDG_DATA_HOME=${CMAKE_CURRENT_BINARY_DIR}/home/.local/share;XDG_CACHE_HOME=${CMAKE_CURRENT_BINARY_DIR}/home/.cache;TMPDIR=${CMAKE_CURRENT_BINARY_DIR}/home/tmp"
    TIMEOUT 120)
