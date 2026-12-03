# Backlog for Phases 2 and 3

Sources: the 2026-11-26 full review, the Phase 1 integration check (Abu Bakr) and the Phase 1 output gate (Umar).

## Phase 2: security, crashes and correctness
- ~~**Git config code execution.**~~ (fixed by 1.1.6, confirmed by the second QA pass; the commit dialog listing too in 1.1.7) Opening a file inside a repo with a hostile `.git/config` (`diff.external`, `core.fsmonitor`) runs commands.
- ~~Missing `--` in git calls.~~ (done in 1.1.7)
- **Language servers start automatically, with no trust prompt.**
- ~~Plugins that are disabled are still loaded.~~ (fixed by 1.1.6, confirmed by the second QA pass)
- ~~Remote files are downloaded to a predictable, world-readable path in /tmp.~~ (fixed by 1.1.6, confirmed by the second QA pass)
- The LLM API key is stored in plaintext.
- The remote-file mapping is lost after a session restore.
- **Editing commands that corrupt text:**
  - Alt+Up duplicates the line;
  - Tab with a selection replaces the selection;
  - Shift+Tab unindents only the first line;
  - Replace All with an empty search string.
- Find Next and Find Previous ignore the search options.
- **Crashes:**
  - Evaluate Selection after its tab is closed;
  - LSP use-after-free when a tab closes during server init;
  - ~~a Content-Length overflow in the LSP client hangs the GUI.~~ (fixed by 1.1.6, confirmed by the second QA pass)
- **LSP client:**
  - 30 s GUI stalls on a blocked pipe;
  - the message framing desyncs;
  - URIs are not encoded;
  - ~~stderr is never read and grows without limit.~~ (fixed in 1.1.7)
- Menu commands (sort, duplicate, case) bypass the read-only key guard. Nothing reaches disk, because save is refused, but the tab is marked modified.
- The plugin API's `currentText()` returns `toPlainText()`, so a plugin's read-modify-write loses U+00A0. This is a public interface, so the change is high-risk. (integ m5)
- A forward that arrives during startup restore can be acknowledged and then dropped. (integ m4, fixed in T1.9)
- **Writers outside P1.12** (spec `2026-11-28-atomic-short-write.md` §2; P1.12 fixed only `Document::writeAtomic` and `FileUtils::writeFileAtomic`):
  - `ThemeManager` theme writes (`theme.cpp:692, 765`): truncate in place, result ignored.
  - `LLMEvaluator::saveEndpoint` (`llmevaluator.cpp:132`): truncates the endpoint config (including the API key) in place, result ignored.
  - Hex viewer Export Selection (`hexviewer.cpp:435`): reports success unconditionally. Left out of P1.12 because it is an explicit export to a path the user chose, in a rare flow — not because it cannot overwrite (it can).
  - `Document::saveRecovery` (`document.cpp:663`; the spec cites 542, before P1.11 moved it): live writer with no reader: removal candidate. `DocumentManager::saveRecoveryData` calls it on `m_recoveryTimer`; `recoverableDocuments`, `recoverDocuments`, `loadRecovery` and `hasRecoveryFile` have no callers, so a truncated `.recovery` file loses nothing. See also gate f under Phase 3.

- **Found during Batch C reviews (1.1.4):**
  - Ctrl+V on a column selection: ruled Notepad++ parity in 1.1.5 (no change). The unreachable `pasteAtColumn` branch in `Editor::handleShortcut` goes to the dead-code spec.
  - ~~The Window menu lists pane 1 only.~~ Fixed in 1.1.5.
  - ~~Moving the only pane-1 tab to pane 2 leaves pane 1 empty.~~ Fixed in 1.1.5.
  - ~~Restored drafts come back in a different order.~~ Fixed in 1.1.5.
  - ~~`.h` is detected as C.~~ Fixed in 1.1.5 (`.h` → C++, as Notepad++).
  - ~~Language-menu change leaves the document on the old LSP server.~~ Fixed in 1.1.5.
  - ~~`workspace/applyEdit` is unsupported.~~ Fixed in 1.1.5.
  - Remote: ~~F4 in-place upload can truncate~~ (fixed in 1.1.5, except a remote disk-full during the final copy) the remote file if the connection drops mid-write; F5 non-UTF-8 remote names; F6 non-POSIX remote login shells.
  - Cursor movement is slow on very long single lines.
  - A lone CR leaves the UTF-16 position index stale.
  - Function List gaps.
  - About a million replacements in Replace All take several seconds.

- **Found during Batch D reviews (1.1.5):**
  - ~~Mark All and Find All "in selection" still use the full start-to-end range on a column selection.~~ Fixed in Batch E3 (Count too; each row of the column selection, as Replace All).
  - Closing pane 1's last tab while pane 2 has documents opens a new Untitled tab in pane 1 instead of collapsing the view.
  - Multiple carets with a rectangular clipboard use Scintilla's default paste, not Notepad++'s `pasteToMultiSelection`.
  - Session restore opens every document in the first view; recording the pane needs a `session.json` change (spec).
  - `LSPManager::clientForDocument` recomputes the project root on each lookup; creating or removing a marker file (e.g. `Cargo.toml`) while a document is open quiets hover and completion until it is reopened.
  - `.ino` mapping to C++ not checked against Notepad++.
  - `src/core/session.cpp` is 580 lines (Batch D4 cleanup).

## Phase 3: performance, features and cleanup
- **Length rule.** About 78 legacy functions are over 50 lines; split them. The Phase 1 grandfathering ruling lapses here. (gate a)
- ~~**The Auto-save / recovery timer always runs** (`mainwindow.cpp:85`) and writes `recovery/*.recovery` files that hold user text and are never read. Remove the timer and the hidden preference. (gate f)~~ Done in 1.1.6 (recovery files retired; existing ones left in place).
- ~~When the socket path is too long, reword the "not responding" message. (gate g)~~ Done in Batch D3: a too-long path falls back to /tmp/prime-edit-<uid>/, and the message tells an unreachable holder from one that did not answer in time.
- **Large files.** Wire the memory-mapped `LargeFileReader` viewport (files over 1 GB). Reloading a partial view empties its display. (integ m3)
- **Memory and speed:**
  - the Document Map's hidden pixmap (420 MB for a 49 MB file);
  - highlighting runs synchronously over the whole document;
  - `toPlainText()` is called on every keystroke;
  - the text is held twice, in the PieceTable and the QTextDocument.
- A true shared-document Clone, using a per-document holder.
- Preserve mixed line endings per line, instead of normalising to the majority.
- Detection for ISO-8859-6 and windows-1256.
- Make D12's "no write permission" a read-only cause. Today Save refuses it. (integ m2)
- ~~Remove the dead stub scaffold in `tests/regression/support.h`, and the dead `RecoveryDialog`.~~ Done in 1.1.6.
- The spec's contract table is missing `canonicalName`, `detectCharset`, `showAction`/`showChoice` and `originalFilePath`. (integ m7)
- ~~Unreachable UI: wire up or remove the file explorer, hex viewer, theme editor and git diff viewer.~~ Done in 1.1.6: hex viewer and git diff viewer removed, theme editor wired as the Style Configurator; the file explorer is kept for the folder pane.
- The `.deb` and AppImage are built by hand. Commit the packaging script.
- ~~**A draft whose text starts with U+FEFF loses it on restore** (found in the 1.1.6 recovery work).~~ Done in 1.1.7 (spec `2026-12-02-restore-safety-remote-and-feff.md`): the draft writer stores U+FEFF as `\ufeff` and the reader escapes raw ones, so older drafts recover too. `test_a2_leading_feff::draftKeepsLeadingFeff` passes; more cases in `test_restore_safety`.
- **The Preferences "New Document > Encoding" combo lists no UTF-16 BOM variants** (found in W2, 1.1.6). Since 1.1.6 reads `files.encoding` for new documents, a value the combo does not list is overwritten when Preferences is opened and OK is pressed.

## Found during the 1.1.6 reviews
- **Test harness:** a suite binary run directly (not through ctest) uses the real `~/.qttest`; `isolateFromUserData` guards only the PrimeEdit profile. Add a harness-wide guard that refuses to run unless HOME is the suite's isolated home (W3 already does this for its own suite).
- ~~**Themes:** two theme files declaring the same name: the later one hides the other (nothing is lost; the hidden one returns if the winner is deleted). Log or surface it.~~ (fixed in 1.1.7: the second is listed with "(imported)")
- **Size limits:** `src/ui/theme.cpp` (910 lines) and `src/ui/themeeditor.cpp` (513) are over the 500-line file limit; `MainWindow::setupUi` (141) and `setupMenus` (405) are over 50. For D4.
- **Deferred by the dead-code spec:** named sessions (File > Save/Load Session; sanitise the name first), Shortcut Mapper, plugin `addMenuItem`/`addToolBarButton` no-ops, unconnected signals and the remaining no-caller methods (D4), per-language style editing, the auto-close-brackets preference, the unreachable `pasteAtColumn` branch.

## Found during the 1.1.7 reviews
- **Encoding detection:** a BOM-less UTF-16LE file holding a single Hangul syllable (high byte C2–D7) directly followed by U+00A0–U+00BF can still be read as UTF-8; saving would rewrite it as UTF-8 (Umar re-check N1). Very short UTF-8 files dense with NULs still open as UTF-16LE, losslessly, as before (N2).
- **Notification queue:** `NotificationBar::showInfoWhenFree` does not drop duplicate waiting messages, and the once-per-command init-failure key ignores the server's args (N3).
- **Plugins:** the private-group check cannot see accounts whose primary gid is the group but who are not listed as members (E1 m3; same blind spot as OpenSSH).
- **Style Configurator:** Save over an existing user theme's name overwrites it without asking (QA2 unconfirmed).
- **LSP:** servers inherit PrimeEdit's working directory, not the trusted project root (QA2 unconfirmed). A server whose command is not found is still silent.
- **Process:** a test-only commit that does not compile alone (E4 12f6f59) lands non-building in merge history; next time commit a stub with the tests.


## Found during the 1.2.0 (folder pane) work
- ~~**Folder pane Stage 2, the context menu**~~: done in 1.2.1 (PRs #67, #68).
- **Folder pane: deferred from Stage 1.** Several root folders at once; a toggle that hides ignored files; drag-and-drop moves inside the tree; remote (ssh) folders; preview state kept in the session; remembering the dock's width.
- **Preview tab title shows upright while a tab is dragged,** and for about 300 ms after. Only Qt knows the drag offset, so Qt paints alone then (`src/ui/tabbar_preview.cpp`).
- **No third-party notice for the toolbar icons.** The Material Design Icons paths in `resources/icons/toolbar/` (Apache-2.0) have no NOTICE or attribution file; add one.

## Found during the 1.2.1 (folder pane Stage 2) work
- **Message boxes are not themed.** `Theme::toStyleSheet` styles the main window, menus, toolbars, status bar and tabs, but not `QDialog` or `QMessageBox`, so every dialog stays light in the dark theme.
- **Folder pane: still deferred.** Selecting several items at once; drag-and-drop or cut-and-paste moves; undo inside PrimeEdit; notifying plugins of renames and deletions (a plugin API change).
- **The trash dialog's unsaved-changes count** includes a modified tab reached through another hard link, which the operation then leaves alone (G-1). The sentence stays true but can overcount.

## Found during the 1.2.2 (Outline default) work
- **Outline dock's own toggle (Umar #70 m3, minor, pre-existing):** the Outline dock's `toggleViewAction()` still appears in Qt's right-click dock menu. Showing the panel from there bypasses View > Markdown Outline, and the next tab switch hides it again. Hide it the way the Folder pane does (`mainwindow_folder.cpp`).

## Found during the 1.2.3 (D4 code-standards refactor) work
- **D4b snapshot gaps (Umar #73 minor 1):** no 2-byte `FF FE` file in the LargeFileReader BOM cases, and no large-file final match line without a trailing newline (the `lineEnd < 0` branch). Both pieces of code were moved unchanged.
- **Session snapshot depends on Qt's hash order (Umar #73 minor 2):** `test_d4b_session` pins bookmark order via `QHashSeed::setDeterministicGlobalSeed()`, so a Qt upgrade may need the expected data refreshed. The underlying problem: session.json writes bookmarks in QSet order, which is nondeterministic in production.
- **MainWindow decomposition (mainwindow.h 673 > 500; Umar #74 ruling (a), residual accepted):** extract RemoteFiles (~20 declarations), FolderPane/Preview/FileOps (~50) and NppSearch (~30) into helper classes. This changes class boundaries and touches mainwindow_remote/_folder/_preview/_fileops/_npp*, so it needs its own brief. Cheap trim for whoever next touches the header: drop the unused includes QTabWidget, QMenuBar and QStatusBar.
- **D4a snapshot limits (Umar #74 M4):** no no-editor menu state, no loaded settings, no toolbar or status-bar dump. Umar covered these with a function-level static comparison for this PR.
- **D4c snapshot gaps (Umar #71 minor 2):** the SearchDialog button test cannot tell which history combo a button reads, because setSearchText fills all four. The status-bar `themeChanged` connect is not dumped. Code was verified correct by reading. Hardening: give each combo distinct text before clicking; dump ThemeManager receivers.

## Found during the 1.2.4 (save and startup fixes) work
- **Shutdown ack window narrowed, not closed (Umar re-check note 1):** `stopListening()` at `aboutToQuit` closes the server, but a client already connected that sends its line in the same few milliseconds is still acked, and requests acked between the event loop ending and `aboutToQuit` are lost the same way. Closing it fully: abort the context's child sockets in `stopListening` and check a stopped flag in `handleRequest`.
- **Launch order inside a nested event loop (Umar re-check note 2):** if a slot on `openRequested` runs a dialog during `flushPending`, a request arriving then is emitted ahead of the rest of the flushed list. Nothing is lost; only tab order changes.
- **Status bar after Save as UTF-8 (Umar #76 gate, pre-existing):** a successful Save as UTF-8 does not refresh the status bar, which shows the old encoding until the cursor moves.
