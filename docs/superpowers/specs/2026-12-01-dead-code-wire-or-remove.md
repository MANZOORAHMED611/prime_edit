# Dead code: wire or remove

**Status:** Approved (Umar round 2, scoped re-check)
**Date:** 2026-12-01 · **Base:** `master` at `b53bce2` (1.1.5) · **tier: T3.** It removes features: compiled, unreachable components, and three `settings.json` keys. It also changes how theme files, which are stored user data, are written.
**fixes_artifact:** prime-edit 1.1.5 (`prime-edit_1.1.5_amd64.deb`, tag `v1.1.5` on `b53bce2`).
**Backlog source:** `docs/superpowers/backlog-phase2-3.md` Phase 3: "Unreachable UI: wire up or remove the file explorer, hex viewer, theme editor and git diff viewer", and "Remove the dead stub scaffold in `tests/regression/support.h`".
**Evidence:** a read-only inventory of `b53bce2`. Every row below cites `path:line`, and the spot checks were repeated by the orchestrator: no listener for `referencesResult`, no reader for `defaultEncoding`, the theme file name built from the JSON `name`, and `validateHadith` connected to nothing. Companion spec: `2026-12-01-retire-recovery-files.md`, which owns `RecoveryDialog`, the recovery timer and the `autoSave*` keys.

## 1. Objective

Every class compiled into PrimeEdit is reachable, and every visible or registered command does something. The rule for each item: **wire it if Notepad++ has it and the code is close to working; remove it otherwise.** Items that need their own design are deferred by name (§3.4), not left ambiguous.

**Measured target:** `src/` goes from **34 214 lines** to about **31 700**, with no user-visible command removed. Six menu commands that Notepad++ has and that today do nothing or don't exist are wired. Find References shows its results.

## 2. Principles

- **Notepad++ parity decides.** Core Notepad++ features get wired. Plugin-only features (hex editor, git staging UI, XML schema validation) are removed. PrimeEdit's own git integration (`GitCommitDialog`, gutter markers) covers git.
- **Security beats reuse.** A component that would need its security model rebuilt before use is removed, not wired. `GitDiffViewer` runs raw `QProcess("git")` without `GitSafe` (`gitdiffviewer.cpp:275-278`), so a cloned repo's diff driver, textconv or fsmonitor would run programs. It also blocks the GUI thread.
- **Pure removal changes no behaviour.** W1 must leave every existing suite green, apart from test sections that exercise only removed classes (§5).

## 3. Scope

### 3.1 W1: remove (owner Abdullah, branch `chore/w1-remove-dead-code`)

| # | Remove | Evidence | Lines |
|---|---|---|---|
| R1 | `HexViewer`, `HexViewerWidget` | Never constructed. `loadFile` reads the whole file with no size cap (`hexviewer.cpp:361-368`). Notepad++ has it only as a plugin. | 548 |
| R2 | `GitDiffViewer`, `GitStagingDialog` | Never constructed. Bypasses GitSafe, as above. `stageHunk` stages the whole file (`:204-216`), and `discardChanges` runs `checkout --` without confirmation (`:219`). | 434 |
| R3 | The schema and hadith chain: `ValidationPanel`, `SchemaValidator`, `IslamicBridge`, and `MainWindow::validateHadith`/`onHadithValidated`/`loadSchemaForDocument`/`validateCurrentDocument` with their members | `validateHadith` is connected to nothing. `loadSchemaForDocument` (`mainwindow_extended.cpp:1013`) has no caller and is the only creator of `m_schemaValidator`, so validation always returns early. `IslamicBridge` posts to `http://localhost:8000` (`islamicbridge.h:66`). **See Q1.** | ~800 |
| R4 | `PieceTable` | No `src/` user since the Scintilla migration; it appears only in comments (`session.cpp:298-299`). | 607 |
| R5 | Stubs and no-op members: `MainWindow::columnMode` (Alt+drag already gives column mode); `ToolbarManager::updateToolbarState` (empty); `Settings::value`/`setValue`/`m_customSettings` (never persisted, no callers); `MainWindow::openFilePaths`, `switchToTab`; `DocumentManager::documentCount`; `FileUtils::isTextFile`, `relativePath`, `joinPath`, `fileExtension`, `fileBaseName`, `createBackup`, `restoreBackup` | Each has only its declaration and definition (`git grep -w` over `src/` and `tests/`). | ~150 |
| R6 | Hidden settings: the `editor.minimap` key, its hidden checkbox (`preferencesdialog.cpp:105`), `Settings::showMinimap`/`setShowMinimap`/`minimapChanged`, and the `minimapChanged` connection (`mainwindow.cpp:241`). **One behaviour change:** today Preferences > Restore Defaults calls `Settings::reset()`, which emits `minimapChanged(true)` (`settings.cpp:208`) and pops the Document Map open; after R6 it does not (startup already ignores the key, R9 in `test_review_batch2`). Also the `files.trimTrailingWhitespace` and `files.insertFinalNewline` keys with their hidden checkboxes (`:183-186`; no save path reads them; `Editor::trimTrailingWhitespace` is the Edit command, unrelated) | No reader except the Restore Defaults side effect above. | ~40 |
| R7 | Test scaffolding: `PRIMEEDIT_REGRESSION_STUB_MAIN` and `kStubSkipExitCode` (`tests/regression/support.h:55-77`) and the matching `SKIP_RETURN_CODE 77` (`tests/regression/CMakeLists.txt:85`); the stale "EXPECTED RED until T1.5" comment (`.github/workflows/build.yml:52-56`) | Used by no suite. | ~30 |

The builder re-verifies each R5 symbol with `git grep -w` immediately before deleting it. A symbol with a caller is kept and listed in the receipt.

### 3.2 W2: wire Notepad++ commands that exist as stubs or unreachable code (owner Ali, branch `feat/w2-wire-npp-commands`)

| # | Command (Notepad++ location) | Today | Wiring |
|---|---|---|---|
| C1 | View > Show Symbol > **Show Wrap Symbol** | `toggleWrapSymbol` shows "not yet implemented" (`mainwindow_extended.cpp:73-77`) and is connected to nothing | A checkable action holding window-level state: `SCI_SETWRAPVISUALFLAGS` (`SC_WRAPVISUALFLAG_END`) on every open editor in both panes and on each editor created while it is on. Not persisted (the sibling Show Symbol toggles are not persisted either, `mainwindow_extended.cpp:49-55`); persisting the whole Show Symbol group is a backlog item |
| C2 | View > **Synchronize Vertical Scrolling** / **Synchronize Horizontal Scrolling** | Stubs (`:102-112`), not connected | Two checkable actions. While on and split, scrolling one pane scrolls the other by the same delta, as Notepad++ does: vertical in lines (`SCI_GETFIRSTVISIBLELINE`), horizontal in pixels (`SCI_GETXOFFSET`, Scintilla's own unit). A re-entry guard stops the mirrored scroll from echoing back. They are greyed when not split, and turn off on unsplit |
| C3 | Edit > **Begin/End Select** (menu only; Ctrl+Alt+B is already Select-between-braces, `mainwindow_npp_search.cpp:50`) | Stub (`:706-710`) | The first call records the anchor; the second selects from the anchor to the caret. The anchor resets when the document changes |
| C4 | View > **Fold Current Level** / **Unfold Current Level** (Ctrl+Alt+F, Ctrl+Alt+Shift+F, as in Notepad++) | `foldCurrentLevel`/`unfoldCurrentLevel` work but have no menu entry or shortcut (`:571-586`) | `foldAt` today returns early unless the caret line is a fold header (`editor_margins.cpp:218-224`), so the commands must change: use the caret line if it is a fold header, otherwise `SCI_GETFOLDPARENT` of it (Notepad++ folds the enclosing block). Then menu entries and shortcuts, enabled like Fold All (`mainwindow.cpp:1965-1968`). `toggleFold` gets View > Toggle Current Fold with the same header-or-parent rule |
| C5 | File > **Close Multiple Documents** > Close All but This / Close All to the Left / Close All to the Right | The methods exist (`:590-606`) and tests call them, but they appear only in the tab context menu, through `closeTabsInPane` | A File submenu that calls the same `closeTabsInPane` path, so unsaved prompts and draft handling stay identical. The three now-redundant `MainWindow::closeOtherTabs`/`closeTabsToRight`/`closeTabsToLeft` are either made thin wrappers over it or replaced in tests |
| C6 | **Find References** (Shift+F12) results | The request is sent (`mainwindow_extended.cpp:796-810`), but `LSPClient::referencesResult` (`lspclient.cpp:457`) has no listener, so the shortcut silently does nothing | Connect `referencesResult` per client where the bridge already connects the other result signals (`lspbridge.cpp:52` pattern). Results go to `SearchResultsPanel` as one group, "References to `<symbol>`", with file:line rows that open on activation; each row's `lineText` (`searchengine.h:16`) comes from the open document if the file is open, else from the file on disk. Zero results shows "No references found" in the status bar |
| C7 | Preferences > New Document > **Encoding** | A visible combo that writes `files.encoding`; nothing reads it | New untitled documents take this encoding; an unknown or empty value falls back to UTF-8. Opening existing files is unaffected (detection wins), as in Notepad++ |

### 3.3 W3: Style Configurator (owner Uthman, because it writes theme files; branch `feat/w3-style-configurator`)

`ThemeEditorDialog` (721 lines) compiles against the current `Theme`/`ThemeManager` API, and the menu action already exists, hidden (`mainwindow.cpp:568`). The save path is unsafe. Before the dialog is reachable:

| # | Change |
|---|---|
| T1 | **Theme file paths are contained and stable.** `ThemeManager::saveTheme`, `importTheme` and `deleteTheme` build `<themes>/<name>.json` from the JSON `name` (`theme.cpp:693-694, 714`). An imported theme named `../../../.config/PrimeEdit/PrimeEdit/settings` would overwrite `settings.json`. New rule: (a) every theme loaded from disk records its source path (`m_themeFiles[name]`, filled in `loadThemes`, `theme.cpp:676-684`); saving or deleting a loaded user theme writes or removes **that** path, so `Café.json` stays `Café.json`. (b) A theme with no file yet gets a slug of its name (`[A-Za-z0-9 _-]`, at most 64 chars; empty, `.` or `..` become `theme`); if that file exists and belongs to another theme name, a numeric suffix is added (`AB-2.json`). (c) Before any write or remove, the canonical path must lie inside the canonical themes directory, else the call fails with a message. |
| T2 | **Theme writes are atomic and private.** They go through `FileUtils::writeFileAtomic`, 0600 in the 0700 data directory (as C4 did for the other persistence files). A failed write reports and leaves the old file. |
| T3 | **Built-in themes are read-only.** Saving from the dialog under a built-in name asks for a new name (Notepad++ copies a theme the same way). Importing a theme whose `name` is a built-in or an existing user theme never overwrites: it is renamed `<name> (imported)`, then `(imported 2)` and so on, and the status bar says so (`importTheme` → `saveTheme` never prompts today, `theme.cpp:752-762`). |
| T4 | `exportTheme` exports the theme being edited, not the saved copy with the same name. |
| T5 | Show the "Style Configurator..." action and open the dialog. The dialog today has Save, Load, Export, Import, Reset and Close and previews in a local `QTextEdit` (`themeeditor.cpp:395-405`). Add **Apply**: applies the working copy to every editor and the window live through `ThemeManager`, without writing a file or changing `Settings::theme`. **Save** writes the file (T1/T2); if the saved theme is the one being applied, it also sets `Settings::theme` to its name. **Close** with applied-but-unsaved changes restores the theme named by `Settings::theme` (the one active when the dialog opened, unless Save changed it); Esc does the same. |

The dialog edits 34 of the ~43 theme colours. The missing fold/bookmark margin, indent guide, whitespace, mark and brace colours are added in W3 if each is a plain colour field already in `Theme`. Otherwise they are listed as a follow-up. Per-language style editing (the full Notepad++ Style Configurator) is out of scope (§3.4).

### 3.4 Deferred by name (not in this spec)

| Item | Why deferred | Where it goes |
|---|---|---|
| `FileExplorer`, `GitStatusDelegate` | The base of the folder pane | Folder-pane spec |
| `LargeFileReader`, `SearchEngine::searchLargeFile` | Wiring them is the >1 GB perf work | Perf backlog |
| Named sessions (`Session::saveSession`/`loadSession`/`savedSessions`/`deleteSession`, called only from tests) | Notepad++ has File > Save/Load Session, but wiring writes `sessions/<name>.json` and the name is used raw in the path (`session.cpp:143-147`), so stored data and the path need their own design | Own spec, before the second QA pass if Mohammed wants it in level 1 |
| Shortcut Mapper (hidden, `mainwindow.cpp:569`, no implementation) | A feature, not dead code | Backlog |
| `PluginEditorAPI::addMenuItem`/`addToolBarButton` no-ops (TODO PLUGIN-1/2) | A public plugin interface | Own spec |
| Unconnected signals (`documentOpened`, `commandSelected` and others) and the remaining no-caller methods on `MacroRecorder`, `PluginManager`, `LanguageManager` and `RemoteConnection` | Harmless, small, and adjacent to live code | D4 code-standards pass (last) |
| Per-language style editing; `autoCloseBrackets` preference | Features | Backlog |

## 4. Contracts

- **`settings.json`.** `editor.minimap`, `files.trimTrailingWhitespace` and `files.insertFinalNewline` are no longer read or written, so they drop out at the first save. The loader reads only the keys it knows, so old files load. No key is added: Show Wrap Symbol and sync scrolling are window state, not persisted. C7 reads the existing `files.encoding`.
  - **Rollback:** 1.1.5 reading a file without the three keys uses its defaults. They are inert in 1.1.5 too, so nothing changes. 
- **Theme files** (`<AppData>/themes/*.json`).
  - **Reading** is unchanged, so every existing file still loads.
  - **Existing files keep their names:** an edited loaded theme is written back to the file it came from (§3.3 T1a). Only a theme with no file yet gets a slugged name ("My Theme/2" → `My Theme2.json`, with a suffix on collision). 1.1.5 loads any `*.json` in the folder, so it reads the new files.
  - **No theme file is renamed or moved; one is deleted only by the user's own Delete of that theme.**
- **Public interfaces.** The plugin API (`EditorAPI`) is unchanged. None of the removed classes are exposed to plugins: checked with `git grep -n -E "HexViewer|GitDiffViewer|SchemaValidator|IslamicBridge|PieceTable" -- src/plugins src/ui/editorapi*` → nothing.
- **Session, draft and macro formats:** unchanged.

## 5. Test strategy

**W1.**
- Pure removal: every existing suite stays green except the sections that test only removed classes, which are removed with them:
  - `tests/validation/test_all_features.cpp` section 1 (PieceTable) and section 5 (SchemaValidator);
  - `crash_test.cpp`, the PieceTable cases of section 4 and section 10.
- These suites are built and run in CI (`build.yml` lines 48 and 101), so the build proves it.
- The receipt lists every removed symbol with a `git grep -w` showing zero hits, and the binary size before and after.
- R6 changes existing tests (no guarantee lost):
  - `test_review_batch2::documentMapHiddenAtStartupWhateverIsStored` writes `{"editor": {"minimap": <bool>}}` into `settings.json` instead of calling `setShowMinimap`; the guarantee (map hidden at startup) stays.
  - `cleanup()` drops `setShowMinimap(false)` and the `m_fresh*` reads of the removed getters (`:170-177`).
  - `freshProfileHasSaveRewritesOff` and `storedSaveRewriteChoicesAreHonoured` (R10, `:395-430`) are removed: they test getters of keys that nothing reads. The guarantee R10 protected (a save never trims or adds a final newline unasked) holds because no such code exists, and `test_w1_settings_keys` adds a save round trip proving it: a file with trailing spaces and no final newline saves byte-identical.
  - `preferencesHasNoDocumentMapControl` and `preferencesHasNoInertSaveRewriteControls` stay.
  - New: Restore Defaults leaves a hidden Document Map hidden (fails today).
- R6: a case in a new `test_w1_settings_keys` loads a `settings.json` with the three keys plus a live key, checks that the live key applies, and that the next save omits the three. It fails on `b53bce2`, where the save writes them.

**W2.** Test-first, in a new suite `test_w2_npp_commands`. Each case fails on `b53bce2`:
- C1: toggling sets `SCI_GETWRAPVISUALFLAGS` on editors in both panes and on a tab opened afterwards; toggling off clears all of them.
- C2: split, enable vertical sync, scroll pane 1 by 10 lines, and pane 2's first visible line moves 10. The same for horizontal by columns. The actions are disabled when not split, and unsplit turns sync off.
- C3: anchor at 5, caret at 20, second invocation selects [5, 20). An edit between the two calls resets the anchor.
- C4: actions exist with Ctrl+Alt+F / Ctrl+Alt+Shift+F, and no other `QAction` **or `QShortcut`** child of the window has either sequence (F12/Shift+F12 are `QShortcut`s, `mainwindow.cpp:695-701`); on a nested C++ fixture, with the caret inside a block body (not on its header), fold current level folds the enclosing block only; the same with the caret on a header.
- C5: from the File submenu, with a modified tab to the left, Close All to the Left raises the same save prompt and keeps the draft exactly as the tab context menu does. Asserted against `closeTabsInPane` behaviour.
- C6: a fake LSP server (the `test_d3_lsp_remote` fixture pattern) answers `textDocument/references` with 3 locations. The results panel shows 3 rows, and activating one opens the file at the line. Zero locations gives the status message.
- C7: with `files.encoding` = UTF-16 LE BOM, a new tab saves with that BOM; with an unknown value, a new tab is UTF-8. Opening an existing UTF-8 file still detects UTF-8.

**W3.** Test-first, `test_w3_style_configurator`:
- T1: import themes named `../../escape`, `..`, empty, and 200 chars. No file is written outside the themes directory (the parent directories of an isolated HOME are listed before and after), and slugs follow §3.3. **Non-ASCII round trip:** a user file `Café.json` with name "Café" is loaded, edited and saved, then reloaded: the edit is there, and the directory holds `Café.json` only. **Collision:** save new themes "A/B" then "AB": two files, neither overwritten, both load with their own colours. Delete removes the loaded theme's real file.
- T2: a save onto a read-only themes dir fails, reports, and leaves the old file byte-identical; a new file is mode 0600.
- T3: saving under a built-in name prompts and does not overwrite; importing a file whose name is "Monokai" creates "Monokai (imported)" and leaves the built-in unchanged.
- T4: export after editing a colour contains the edited colour.
- T5: the action is visible; Apply changes an editor's background without writing a file or changing `Settings::theme`; Close after Apply restores the previous colours; Save then Close keeps them and sets `Settings::theme`.

**Gate run.** Per workstream, the receipt carries the literal commands and their output:
- build and full ctest: `cmake -S . -B build-rel -DCMAKE_BUILD_TYPE=Release -DOPENGL_INCLUDE_DIR=/usr/include && cmake --build build-rel -j8 && (cd build-rel && QT_QPA_PLATFORM=offscreen ctest --output-on-failure)` → 100 % pass;
- the ASan subset (the Batch D list plus the workstream's new suites and every suite it edits), zero sanitizer lines;
- the failing-before output of each new case on the branch's base;
- W1 only: `git grep -n -w -E "<each removed symbol>" -- src tests` returning nothing, and `ls -l` of the binary before and after;
- CI green on the PR.

## 6. Blast radius and rollback

- **W1:** about 2 500 lines removed across `src/ui`, `src/core`, `MainWindow`, `Settings`, `PreferencesDialog` and `tests/validation`.
  - **Risk:** build breaks, caught by CI.
  - **Behaviour risk:** none by construction (unreachable), except R6. R6 is guarded by its test and by being hidden today.
- **W2:** MainWindow menus, split view scrolling and the LSP result path.
  - **Risk:** sync scrolling feedback loops. The test covers both directions, and the implementation must guard re-entry.
- **W3:** theme file writes. This is the one stored-data path. It is guarded by T1/T2 tests and by never touching existing files.
- **Rollback:** revert in reverse stack order (W3, W2, W1, recovery), or install the 1.1.5 `.deb`. Everything written is readable by 1.1.5 (§4).

## 7. Open questions

- **Q1, the hadith/schema chain (R3). Mohammed's call, because it is a feature of his.** It is unreachable in every build: no menu, no shortcut, nothing calls the loader. It needs a service on `localhost:8000` that PrimeEdit does not ship, and the Yameen tooling lives in its own projects.
  - **Recommended:** remove it from PrimeEdit. It stays in git history and can come back as a plugin.
  - **Alternative:** leave it out of W1 and list it as deferred.
  - **Default:** if there is no answer before W1 is dispatched, W1 leaves R3 in place and ships the rest. Removing it waits for an explicit yes, because it removes a feature.
- **Q2, named sessions.** Deferred (§3.4). Does Mohammed want File > Save/Load Session in level 1, before the second QA pass? Default: no; it goes on the backlog.

## 8. Tasks, stacking and definition of done

**Stack order:** recovery (`fix/retire-recovery-files`) → W1 → W2 → W3. All four touch `mainwindow.h`, `mainwindow_extended.cpp`, `settings.{h,cpp}`, `preferencesdialog.cpp`, `CMakeLists.txt` and `tests/validation/test_all_features.cpp`, so:
- Builders may start in parallel from `b53bce2`, but **before its output gate each branch rebases onto the branch below it** (W1 onto recovery, W2 onto W1, W3 onto W2) and re-runs its full gate there. The gate validates the tree that merges.
- If a lower branch changes after review, the branches above it rebase again and re-run ctest; Umar's re-check is scoped to the rebase diff.
- **Integration owner:** the orchestrator. After W3's gate: the combined tree (= W3's tip) gets full ctest, the ASan subset and CI, then the PRs merge in stack order.

**DoD per workstream (each evidenced in the receipt):**
- [ ] Every §5 case for the workstream exists; the new ones failed on the branch base (output pasted) and pass now.
- [ ] Rebased on the branch below; full ctest 100 %; ASan subset clean; CI green.
- [ ] W1: every removed symbol has zero `git grep -w` hits; any R5 symbol found to have a caller is kept and listed; the test edits match §5 exactly.
- [ ] W2: each command reachable from its menu; no shortcut conflict (C4 test); `html-docs/guide.html` lists the new commands.
- [ ] W3: T1–T5 tests pass; no existing theme file renamed or moved (T1 tests); the guide documents the Style Configurator.
- [ ] Tests run only through ctest; nothing touches the real profile or `~/.qttest`.

**Release 1.1.6** (after all four merge): the notes cover the six wired commands, the Style Configurator, Find References, the new-document encoding, the retired recovery files with the folder path (recovery spec Q1-A), the removed hidden settings, and the Restore Defaults / Document Map change.
