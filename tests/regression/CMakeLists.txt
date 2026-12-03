# Phase 1 regression suites (spec docs/superpowers/specs/2026-11-26-phase1-data-loss-fixes.md,
# section 9.2). One executable per file, registered by explicit name: a suite that
# is missing from disk fails the configure instead of silently not running.
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Test)

set(REGRESSION_SUITES
    test_t1_1_save
    test_t1_2_flags
    test_t1_3_encoding
    test_t1_4_persistence
    test_t1_5_cache
    test_t1_6_instance
    test_t1_7_watch
    test_t1_10_session_autosave
    test_t1_11a_direct_write
    test_t1_11b_drafts
    test_t1_12_short_write
    test_t2_1_modified
    test_t2_2_sync
    test_t2_3_folding
    test_t2_4_readonly
    test_t3_1_split
    test_t3_2_save_ui
    test_t3_3_encoding_ui
    test_t3_4_reload
    test_i1_roundtrip
    test_npp_qw1
    test_s0_probe
    test_s1_buffer
    test_s1_load
    test_s2_editor
    test_s2_highlight
    test_s3_lsp
    test_s4_views
    test_s5_rtl
    test_ui_icons
    test_selectall_folds
    test_review_batch2
    test_ui_sweep
    test_readonly_file
    test_restore_undo
    test_wrap_home_end
    test_function_list
    test_a3_completion_eval
    test_a1_git_gutter
    test_a1_lsp_framing
    test_a1_git_vectors
    test_a2_leading_feff
    test_a4_backtab_utf8
    test_b2_replace_find_all
    test_b2_gate
    test_b4_detection
    test_b3_file_safety
    test_b1_find_replace
    test_b1_find_gate
    test_c2_remote
    test_c1_tabs_ui
    test_c3_lsp
    test_c4_privacy
    test_d3_lsp_remote
    test_d2_session_files
    test_d1_editing_ui
    test_retire_recovery
    test_w1_settings_keys
    test_w2_npp_commands
    test_w3_style_configurator
    test_e1_security
    test_e2_core
    test_e2_lsp
    test_e3_find
    test_e3_window
    test_restore_safety
    test_f1_folderpane
    test_f2_gitstatus
    test_f2_recent_files
    test_save_encoding_retry
    test_f2_session_folder
    test_f3_preview
    test_s2_fileops
    test_s2_missing
    test_s2_no_permanent_delete
    test_s2_menu
    test_s2_rename
    test_s2_trash
    test_s2_missing_ui
    test_d4a_mainwindow_snapshot
    test_d4b_tables
    test_d4b_search
    test_d4b_session
    test_outline_default
    test_d4c_dialogs
)

foreach(suite IN LISTS REGRESSION_SUITES)
    add_executable(${suite} ${suite}.cpp support.h)
    target_include_directories(${suite} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../validation)
    target_link_libraries(${suite} PRIVATE prime-edit-core Qt${QT_VERSION_MAJOR}::Test)
    # Process tests (T1.6) launch $PRIMEEDIT_BIN, so building a suite builds the app.
    add_dependencies(${suite} prime-edit)
    add_test(NAME ${suite} COMMAND ${suite})

    # Same isolation as tests/validation, plus a scratch XDG_RUNTIME_DIR so the
    # single-instance socket can never reach a live editor. Qt requires 0700.
    # TMPDIR too: a launched binary sweeps leftover remote-edit session dirs in
    # it at startup, which must never be the developer's /tmp.
    set(home ${CMAKE_CURRENT_BINARY_DIR}/home-${suite})
    file(MAKE_DIRECTORY ${home}/run ${home}/tmp)
    # chmod, not file(CHMOD): that needs CMake 3.19 and the minimum is 3.16.
    execute_process(COMMAND chmod 700 ${home}/run ${home}/tmp)
    set_tests_properties(${suite} PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;HOME=${home};XDG_CONFIG_HOME=${home}/.config;XDG_DATA_HOME=${home}/.local/share;XDG_CACHE_HOME=${home}/.cache;XDG_RUNTIME_DIR=${home}/run;TMPDIR=${home}/tmp;PRIMEEDIT_BIN=$<TARGET_FILE:prime-edit>"
        TIMEOUT 300)
endforeach()

# B4: tclUnbalancedBracesFold guards recorded Lexilla patch 0006, a fix for
# undefined behaviour that only a -fsanitize=undefined build can see. UBSan
# recovers and exits 0 by default, so in such a build the suite must halt on
# the first report or the regression would pass silently.
if(CMAKE_CXX_FLAGS MATCHES "-fsanitize=[^ ]*undefined")
    set_property(TEST test_b4_detection APPEND PROPERTY ENVIRONMENT
        "UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1")
    # C3: the LSP bridge's destroyed() handler once downcast a QObject that
    # was already in ~QObject (UB only UBSan reports), so this suite halts too.
    set_property(TEST test_c3_lsp APPEND PROPERTY ENVIRONMENT
        "UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1")
endif()

# test_s2_editor is split in two halves sharing one header (500-line limit).
target_sources(test_s2_editor PRIVATE test_s2_editor.h test_s2_editor_rows.cpp)
# test_s3_lsp is also its own fake LSP server (--fake-lsp), kept in a second file.
target_sources(test_s3_lsp PRIVATE test_s3_lsp.h test_s3_lsp_server.cpp test_s3_lsp_project.cpp)
# test_c3_lsp is its own fake LSP server (--fake-lsp-c3) and drives MainWindow too.
target_sources(test_c3_lsp PRIVATE test_c3_lsp.h test_c3_lsp_project.h test_c3_lsp_server.cpp
    test_c3_lsp_window.cpp test_c3_lsp_gate.cpp)
# test_d3_lsp_remote reuses the C3 fake language server (--fake-lsp-c3).
target_sources(test_d3_lsp_remote PRIVATE test_d3_lsp_remote.h test_d3_lsp_project.h test_d3_lsp_apply.cpp
    test_d3_remote.cpp test_d3_instance.cpp test_c3_lsp_server.cpp)
# test_w2_npp_commands is its own C3 fake language server too (C6, Find References).
target_sources(test_w2_npp_commands PRIVATE test_w2_npp_commands.h test_w2_references.cpp test_c3_lsp_server.cpp)
# test_s4_views is split in two halves sharing one header (SB5).
target_sources(test_s4_views PRIVATE test_s4_views.h test_s4_views_mw.cpp)
# test_d2_session_files is split in three parts sharing one header (500-line limit).
target_sources(test_d2_session_files PRIVATE test_d2_session_files.h test_d2_files_git.cpp
    test_d2_git_markers.cpp)
# test_ui_sweep is split in two halves sharing one header (500-line limit).
target_sources(test_ui_sweep PRIVATE test_ui_sweep.h test_ui_sweep_large.cpp)
# test_d1_editing_ui keeps its helpers in a header (500-line limit).
target_sources(test_d1_editing_ui PRIVATE test_d1_editing_ui.h)
# test_w3_style_configurator is split in two files sharing one header (500-line limit).
target_sources(test_w3_style_configurator PRIVATE test_w3_style_configurator.h
    test_w3_style_configurator_dialog.cpp)

# test_e2_lsp is its own fake language server (--fake-lsp-e2) and drives MainWindow too.
target_sources(test_e2_lsp PRIVATE test_e2_lsp.h test_e2_lsp_server.cpp test_e2_lsp_window.cpp)
# test_f1_folderpane is split in two files sharing one header (500-line limit).
target_sources(test_f1_folderpane PRIVATE test_f1_folderpane.h test_f1_folderpane_ui.cpp)
# The D4b characterization suites share their snapshot helper.
target_sources(test_d4b_tables PRIVATE test_d4b.h)
target_sources(test_d4b_search PRIVATE test_d4b.h)
target_sources(test_d4b_session PRIVATE test_d4b.h)
# test_f3_preview is split in three files sharing one header (500-line limit).
target_sources(test_f3_preview PRIVATE test_f3_preview.h test_f3_preview_panes.cpp
    test_f3_preview_reveal.cpp test_f3_preview_follow.cpp)

# Vendored Scintilla/Lexilla are unmodified except for the recorded patches
# (spec section 3.9, spec change SC6). Offline: compares every vendored file
# against MANIFEST.sha256, which tools/vendor_scintilla.sh writes after
# applying the patches.
add_test(NAME vendor_manifest
    COMMAND sha256sum --quiet --strict -c third_party/MANIFEST.sha256
    WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})

# Every recorded patch is present in the tree: it reverses cleanly in a dry
# run. -f keeps patch from prompting; never -t/--batch, which passes a patch
# that was never applied.
add_test(NAME vendor_patches
    COMMAND sh -c "for p in third_party/patches/*.patch; do [ -e \"$p\" ] || continue; echo \"checking $p\"; patch -f -d third_party -p1 -R --dry-run --fuzz=0 -i \"$PWD/$p\" || exit 1; done"
    WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})

# The package ships one app icon, the PrimeEdit PNG, as 1.0.2 did. A
# scalable icon of the same name wins over it in the launcher, and the old
# pre-rebrand placeholder SVG once shipped that way.
add_test(NAME package_icons
    COMMAND sh -c "d=$(mktemp -d) && cmake --install \"$0\" --prefix \"$d\" >/dev/null && found=$(cd \"$d\" && find share/icons share/pixmaps -type f 2>/dev/null | sort) && rm -rf \"$d\" && echo \"$found\" && [ \"$found\" = share/icons/hicolor/256x256/apps/prime-edit.png ]" ${PROJECT_BINARY_DIR})

# P1.12 case 5: a failed fdatasync is not reachable on ext4 from CTest, so the
# receipt runs this driver under tools/fdatasync_eio_shim.c. Not a test and not
# built by default.
add_executable(sync_failure_driver EXCLUDE_FROM_ALL tools/sync_failure_driver.cpp)
target_include_directories(sync_failure_driver PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../validation)
target_link_libraries(sync_failure_driver PRIVATE prime-edit-core)

# P1.11 strace receipt (re-run for SB1): a direct write that cannot complete,
# run plain and under strace's fallocate EOPNOTSUPP injection. Usage is in the
# source header. Not a test and not built by default.
add_executable(p111_direct_write_driver EXCLUDE_FROM_ALL tools/p111_direct_write_driver.cpp)
target_include_directories(p111_direct_write_driver PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../validation)
target_link_libraries(p111_direct_write_driver PRIVATE prime-edit-core)
# The two A1 git suites share their armed-repository fixture.
target_sources(test_a1_git_gutter PRIVATE test_a1_git.h)
target_sources(test_a1_git_vectors PRIVATE test_a1_git.h)
# C4: a test-only plugin that records when its code runs (test_c4_privacy).
add_library(c4_probe_plugin MODULE c4_probe_plugin/c4_probe_plugin.cpp)
target_include_directories(c4_probe_plugin PRIVATE ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(c4_probe_plugin PRIVATE Qt${QT_VERSION_MAJOR}::Core)
add_library(c4_trap_plugin MODULE c4_probe_plugin/c4_trap_plugin.cpp)
target_include_directories(c4_trap_plugin PRIVATE ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(c4_trap_plugin PRIVATE Qt${QT_VERSION_MAJOR}::Core)
add_dependencies(test_c4_privacy c4_probe_plugin c4_trap_plugin)
target_compile_definitions(test_c4_privacy PRIVATE
    C4_PROBE_PLUGIN="$<TARGET_FILE:c4_probe_plugin>"
    C4_TRAP_PLUGIN="$<TARGET_FILE:c4_trap_plugin>")
# The two B1 find suites share their MainWindow / SearchDialog helpers.
target_sources(test_b1_find_replace PRIVATE test_b1_find.h)
target_sources(test_b1_find_gate PRIVATE test_b1_find.h)
# E1: two files sharing one header; the plugin cases reuse the C4 probe plugin.
target_sources(test_e1_security PRIVATE test_e1_security.h test_e1_security_git.cpp)
add_dependencies(test_e1_security c4_probe_plugin)
target_compile_definitions(test_e1_security PRIVATE C4_PROBE_PLUGIN="$<TARGET_FILE:c4_probe_plugin>")
# test_f2_gitstatus is split in two files sharing one header (500-line limit).
target_sources(test_f2_gitstatus PRIVATE test_f2_gitstatus.h test_f2_gitstatus_refresh.cpp)
# Folder pane Stage 2 (spec 2026-12-02-folder-pane-stage2). test_s2_fileops is
# split in two files sharing one header (500-line limit). It moves fixtures to
# a Trash, so it also starts inside its scratch HOME (spec 6, Trash isolation).
target_sources(test_s2_fileops PRIVATE test_s2_fileops.h test_s2_fileops_trash.cpp)
set_tests_properties(test_s2_fileops PROPERTIES
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/home-test_s2_fileops)
# test_s2_no_permanent_delete reads the sources it checks (C1).
target_compile_definitions(test_s2_no_permanent_delete PRIVATE PRIMEEDIT_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
# The Stage 2 UI suites share test_s2_ui.h. test_s2_rename is split in two
# files sharing a header and is also the E2 fake language server
# (--fake-lsp-e2). test_s2_trash moves fixtures to a Trash, so it starts
# inside its scratch HOME (spec 6, Trash isolation).
foreach(suite test_s2_menu test_s2_trash test_s2_missing_ui)
    target_sources(${suite} PRIVATE test_s2_ui.h)
endforeach()
target_sources(test_s2_rename PRIVATE test_s2_ui.h test_s2_rename.h test_s2_rename_lsp.cpp test_e2_lsp_server.cpp)
set_tests_properties(test_s2_trash PROPERTIES
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/home-test_s2_trash)
# D4c characterization (D4 code-standards refactor): dialog and widget dumps
# compared against tests/regression/data/d4/, split over three files sharing
# one header (500-line limit), with the dumper in its own file.
target_sources(test_d4c_dialogs PRIVATE test_d4c_dialogs.h test_d4c_dump.h test_d4c_dump.cpp
    test_d4c_window.cpp test_d4c_terminal.cpp)
target_compile_definitions(test_d4c_dialogs PRIVATE PRIMEEDIT_SOURCE_DIR="${PROJECT_SOURCE_DIR}")

# D4a: the MainWindow menu/palette/dock snapshot reads its expected dumps
# from the source tree (generated by master before the refactor).
target_compile_definitions(test_d4a_mainwindow_snapshot PRIVATE
    D4_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data/d4")
