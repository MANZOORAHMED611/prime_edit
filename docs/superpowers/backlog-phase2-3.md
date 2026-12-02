# Backlog for Phases 2 and 3

Sources: the 2026-11-26 full review, the Phase 1 integration check (Abu Bakr) and the Phase 1 output gate (Umar).

## Phase 2: security, crashes and correctness
- **Git config code execution.** Opening a file inside a repo with a hostile `.git/config` (`diff.external`, `core.fsmonitor`) runs commands.
- Missing `--` in git calls.
- **Language servers start automatically, with no trust prompt.**
- Plugins that are disabled are still loaded.
- Remote files are downloaded to a predictable, world-readable path in /tmp.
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
  - a Content-Length overflow in the LSP client hangs the GUI.
- **LSP client:**
  - 30 s GUI stalls on a blocked pipe;
  - the message framing desyncs;
  - URIs are not encoded;
  - stderr is never read and grows without limit.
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
- **A draft whose text starts with U+FEFF loses it on restore** (found in the 1.1.6 recovery work). `toJson` writes the character raw, and Qt 6.2.4's `QJsonDocument::fromJson` drops a raw U+FEFF at the start of a string. An escaped `\ufeff` survives. The fix changes the draft write path, so it is stored data and needs a small spec. Guard: `test_a2_leading_feff::draftKeepsLeadingFeff`, today `QEXPECT_FAIL`; an XPASS flags the fix.
- **The Preferences "New Document > Encoding" combo lists no UTF-16 BOM variants** (found in W2, 1.1.6). Since 1.1.6 reads `files.encoding` for new documents, a value the combo does not list is overwritten when Preferences is opened and OK is pressed.

## Found during the 1.1.6 reviews
- **Test harness:** a suite binary run directly (not through ctest) uses the real `~/.qttest`; `isolateFromUserData` guards only the PrimeEdit profile. Add a harness-wide guard that refuses to run unless HOME is the suite's isolated home (W3 already does this for its own suite).
- **Themes:** two theme files declaring the same name: the later one hides the other (nothing is lost; the hidden one returns if the winner is deleted). Log or surface it.
- **Size limits:** `src/ui/theme.cpp` (910 lines) and `src/ui/themeeditor.cpp` (513) are over the 500-line file limit; `MainWindow::setupUi` (141) and `setupMenus` (405) are over 50. For D4.
- **Deferred by the dead-code spec:** named sessions (File > Save/Load Session; sanitise the name first), Shortcut Mapper, plugin `addMenuItem`/`addToolBarButton` no-ops, unconnected signals and the remaining no-caller methods (D4), per-language style editing, the auto-close-brackets preference, the unreachable `pasteAtColumn` branch.
