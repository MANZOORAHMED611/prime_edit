# Retire the write-only recovery files

**Status:** Approved (Umar round 2, scoped re-check)
**Date:** 2026-12-01 · **Base:** `master` at `b53bce2` (1.1.5) · **tier: T2.** It stops writing a class of stored user data and removes the code and a settings key that produce it. It deletes no user file.
**fixes_artifact:** prime-edit 1.1.5 (`prime-edit_1.1.5_amd64.deb`, tag `v1.1.5` on `b53bce2`); every behaviour below ships in it.
**Backlog source:** `docs/superpowers/backlog-phase2-3.md` Phase 3, "The Auto-save / recovery timer always runs" (Phase 1 output gate, finding f), and "the dead `RecoveryDialog`".

## 1. Objective

PrimeEdit keeps two copies of unsaved text. Only one of them is ever read back:

| Mechanism | Writes | Read back by |
|---|---|---|
| **Drafts** (session cache) | `sessions/unsaved/<pos>-<uuid>.json` every 30 s (`MainWindow::backupDrafts`, `mainwindow.cpp:1196-1210`) and on quit | Session restore at the next launch |
| **Recovery files** | `recovery/<md5(path) or uuid>.recovery` every `autoSaveInterval` ms (default 30 000) for every modified document (`DocumentManager::saveRecoveryData`, `documentmanager.cpp:230-237`) | **Nothing.** `recoverableDocuments()`, `recoverDocuments()`, `Document::loadRecovery()`, `hasRecoveryFile()` and `RecoveryDialog` have no caller in `src/`. Only tests call them. |

After this change:

- **R1.** PrimeEdit writes no file under `<AppData>/recovery/` and does not create that directory.
- **R2.** Drafts stay the single store for unsaved work, unchanged. Crash safety does not change, because the files being removed were never read.
- **R3.** The files in a recovery directory left by 1.1.5 or older are not read, changed or deleted (see §7, Q1). If the directory exists, startup still tightens it to 0700, as today (C4), so leftover user text stays private.
- **R4.** The save-failure safety copy, `Document::restoreOriginal` → `<unsaved>.recovered/…` with `recoveryCopyPath()` (`document.cpp:323-344`), is a different mechanism that is read and shown to the user. It is unchanged.

**Measured target:** files written under `recovery/` per session with modified tabs goes **from one per modified document (rewritten every 30 s) to 0**.

## 2. Why retire instead of wire

- **Notepad++ parity.** Notepad++ has a single mechanism, "session snapshot and periodic backup" (Preferences > Backup). PrimeEdit's drafts already are that mechanism, with the same restore-on-launch behaviour.
- **Wiring would add nothing.** A second store at the same 30 s cadence would offer, after a crash, text that the drafts already restore. It would also bring back text from tabs the user deliberately closed or discarded, because recovery files outlive those tabs (see the next point).
- **The files leak and pile up.** A clean quit with unsaved tabs keeps the documents as drafts and never calls `closeDocument` (`documentmanager.cpp:85`), so each modified tab's `.recovery` file outlives the session. An untitled document gets a new `m_uuid` every launch (`document.cpp:33`), so every session with a modified untitled tab adds one more file holding user text. Nothing deletes them. They are private (0600 in 0700, C4), but they hold text indefinitely, even after the user has saved or deleted the original.
- **A hidden setting starts them.** The timer starts unconditionally in the `MainWindow` constructor (`mainwindow.cpp:83-84`), whatever `autoSave` says. The only UI is a pair of controls created hidden (`preferencesdialog.cpp:141-149`).

## 3. Scope

**In:**

| # | Change | Location |
|---|---|---|
| S1 | Remove the recovery timer: `m_recoveryTimer`, `startRecoveryTimer`, `stopRecoveryTimer`, `saveRecoveryData` and `RECOVERY_INTERVAL_MS` | `documentmanager.{h,cpp}` |
| S2 | Remove the never-called readers `recoverableDocuments` and `recoverDocuments` | `documentmanager.{h,cpp}` |
| S3 | Remove `Document::hasRecoveryFile`, `loadRecovery`, `saveRecovery`, `clearRecovery` and `recoveryFilePath`, the `m_uuid` member (`document.h:220`, `document.cpp:33`; read only by `recoveryFilePath`), and the two calls (`finishSave`, `closeDocument`) | `document.h`, `document_edit.cpp`, `document.cpp:361`, `documentmanager.cpp:85` |
| S4 | Remove the timer start/stop and the `autoSaveChanged` connection | `mainwindow.cpp:83-84, 98, 247-253` |
| S5 | Remove `Settings::autoSave`/`setAutoSave`/`autoSaveInterval`/`setAutoSaveInterval`/`autoSaveChanged`, their members, their load, save and reset lines, and the `kDefaultAutoSaveMs`/`kMinAutoSaveMs`/`kMaxAutoSaveMs` constants and `boundedAutoSave` | `settings.{h,cpp}` |
| S6 | Remove the hidden auto-save controls | `preferencesdialog.{h,cpp}` |
| S7 | Delete `RecoveryDialog` and its include in `main.cpp`, and drop both files from `CMakeLists.txt` | `src/ui/recoverydialog.{h,cpp}` |
| S8 | `ensureDirectories()` no longer creates `<AppData>/recovery`; if it already exists it is still tightened to 0700 (`FileUtils::ensurePrivateDir` only when `QDir::exists`) | `main.cpp:69` |
| S9 | Docs: the 1.0-era claims in `html-docs/index.html` (recovery dialog, 5 s auto-recovery timer, the recovery-data path row) are corrected to describe drafts. The `README.md` and `guide.html` text already describes drafts and is unchanged. | `html-docs/index.html:1615-1616, 1812` |

**Out:** the drafts and session cache (unchanged); `restoreOriginal`'s `.recovered` copies (R4); `restoreUnsavedText` (drafts use it); deleting the existing `recovery/` directory (Q1); the other dead code (separate spec, `2026-12-01-dead-code-wire-or-remove.md`).

## 4. Contracts

- **`settings.json`.** The `editor.autoSave` and `editor.autoSaveInterval` keys are no longer read. They are no longer written either, so they drop out of the file at the first settings save. The loader reads only the keys it knows (`settings.cpp:50-70`), so a file that still holds them loads normally.
  - **Rollback:** 1.1.5 reading a file without the keys uses its defaults (`false`, `30000`). These are the values every install already runs with, because the UI to change them is hidden. No behaviour changes on rollback, except that 1.1.5 resumes writing recovery files.
- **No public interface changes.** The plugin API (`EditorAPI`) exposes none of the removed methods (checked: `git grep -n -i recover -- src/plugins src/ui/editorapi*` returns nothing).
- **Session, draft and macro file formats:** unchanged.

## 5. Test strategy

Test-first, in a new suite `test_retire_recovery`. T1, T2, T3 and T5 fail on `b53bce2`. T4 is a guard that passes before and after.

- **T1, no recovery write.** A `MainWindow` with a modified titled tab and a modified untitled tab. Before the window is created, the isolated `settings.json` sets `{"editor": {"autoSaveInterval": 5000}}` (the floor; the key lives in the `editor` object, `settings.cpp:61-63`), and the test calls `Settings::instance().load()` before constructing `MainWindow`, because the constructor reads the interval (`mainwindow.cpp:84` → `documentmanager.cpp:132`). The test compiles and runs unchanged on both trees: `b53bce2` honours the key and the fixed tree ignores it. Wait past one interval with `QTRY_*`. Assert that `<AppData>/recovery` does not exist. Fails today: two `.recovery` files appear.
- **T2, no directory at startup.** A real binary launch in an isolated HOME, as `test_c4_privacy` does (`:318-345`): start with a short `XDG_RUNTIME_DIR`, wait until `PrimeEdit.conf` is 0600 (proof that `ensureDirectories` ran), kill. `sessions/` exists and `recovery/` does not. Fails today. (`--version` cannot be used: it exits in `parser.process`, `main.cpp:49`, before `ensureDirectories`, `main.cpp:133`.) A second launch with a pre-created 0775 `recovery/` ends with it at 0700 and its file unchanged (R3).
- **T3, old files are left alone.** Pre-create `recovery/` holding three files with known bytes and mtimes. One is named `md5(<path of tab A>).recovery`, one `md5(<path of tab B>).recovery`, and one has an unrelated name. Open A and B, edit both, save A, close B with Discard, and quit. All three files are byte-identical with unchanged mtimes. Fails today: saving A deletes A's file (`finishSave` → `clearRecovery`), and closing B deletes B's.
- **T4, drafts unchanged (guard).** Modified titled and untitled tabs; quit; relaunch in the same isolated HOME. Both restore with their text. Existing suites (`test_t1_11b_drafts`, `test_t1_10_session_autosave`, `test_d2_session_files`) already cover this. T4 only adds that the recovery directory stays absent across the cycle.
- **T5, old settings load.** A `settings.json` with `{"editor": {"autoSave": true, "autoSaveInterval": 0, "fontSize": 14}}`. It loads without error, `fontSize` applies, and the next save writes a file without either key.

**Existing tests that test removed code.** These cases are removed or narrowed together with the code they test. This is called out for the gate because it removes test cases:

| Test | Action | Why the guarantee is not lost |
|---|---|---|
| `test_a2_leading_feff::recoveryFileKeepsLeadingFeff` | remove | Recovery files no longer exist. The suite has no draft case today, so the builder first adds `draftKeepsLeadingFeff`: a draft write and restore keeps a leading U+FEFF. That carries the same guarantee onto the store that remains. |
| `test_restore_undo::loadRecoveryIsUndoBaseline` and `recoverDocumentsIsUndoBaseline` | remove | Both readers are deleted. Undo baseline after draft restore is held by `undoAfterRestoreKeepsDraftsAndRoundTrips`, `undoActionDisabledAfterRestore` and `typeThenUndoTwiceStaysOnRestoredText`. |
| `test_c4_privacy::draftsAndRecoveryArePrivate` | narrow to drafts | Draft privacy stays tested. The recovery half is gone. |
| `test_c4_privacy` startup case (`:321`, `:325`, `:351`) | unchanged | It pre-creates `recovery/` at 0775 and expects 0700; S8 keeps tightening an existing directory. |
| `test_c4_privacy::numericSettingsAreClamped` / `numericSettersAreClamped` (`:355-406`) | remove only the `autoSaveInterval` column and its asserts; the `fontSize` and `tabWidth` clamps stay | The 0 ms timer can no longer exist; T5 proves the key is inert. |
| `tests/validation/test_all_features.cpp:709` | drop the `autoSaveInterval` check | Getter removed. The suite is registered in ctest as `test_runner` (`tests/validation/CMakeLists.txt`) and runs in CI, so the build proves the edit. |

**Gate run:** full Release ctest offscreen plus the ASan subset, as for Batch D. Zero sanitizer lines.

## 6. Blast radius and rollback

- **Blast radius:** core (`Document`, `DocumentManager`), `Settings`, `PreferencesDialog`, `MainWindow` constructor and destructor, and `main.cpp` startup. About 200 lines removed and roughly 60 added in tests. No change to the drafts, session restore, save or load paths beyond deleting the `clearRecovery()` call in `finishSave`.
- **Risk:** low. Removing a write-only path cannot lose recoverable data. The one way to get it wrong is to remove something drafts use. Guards: T4 and the existing draft suites; `restoreUnsavedText` and `recoveryCopyPath` stay explicitly out of scope.
- **Rollback:** revert the PR, or install the 1.1.5 `.deb`. Data written by the new version is readable by 1.1.5 (§4). Nothing is migrated.

## 7. Open questions

- **Q1, existing `recovery/` folders (decision for Mohammed; destructive, so it waits for his answer).** Installs of 1.1.5 and older hold stale `.recovery` files with user text.
  - **A (recommended, the default in this spec):** leave them untouched. The release notes name the folder (`~/.local/share/PrimeEdit/PrimeEdit/recovery/`) and say that it is no longer used and can be deleted.
  - **B:** delete the folder at first launch of the new version. This is irreversible, and a user who dug a lost text out of it by hand would lose that option.
  - **C:** import the files as drafts once. Rejected: it resurrects text from tabs the user discarded.
- **Q2, none.** Retire rather than wire follows from §2: wiring cannot add recoverability that drafts lack.

## 8. Tasks and definition of done

One workstream, one PR (`fix/retire-recovery-files`), owner Uthman (core and data). It is first in the stack (see the dead-code spec §8); the dead-code branches rebase onto it.

1. Write T1–T5 and confirm that T1, T2, T3 and T5 fail on `b53bce2` (paste the failing ctest lines in the receipt).
2. Apply S1–S8. Narrow or remove the tests in the §5 table; `draftKeepsLeadingFeff` lands before `recoveryFileKeepsLeadingFeff` is removed.
3. S9 docs and a release-note line (R3 and Q1-A).

**DoD (each item evidenced in the receipt):**
- [ ] T1–T5 pass; the failing-before lines for T1, T2, T3, T5 are in the receipt.
- [ ] `git grep -n -E "saveRecovery|loadRecovery|clearRecovery|recoveryFilePath|hasRecoveryFile|RecoveryDialog|startRecoveryTimer|autoSaveInterval|setAutoSave|m_uuid" -- src` returns nothing.
- [ ] `git grep -n "recoveryCopyPath\|restoreUnsavedText" -- src` still returns the R4 and draft users.
- [ ] Full ctest: `cmake -S . -B build-rel -DCMAKE_BUILD_TYPE=Release -DOPENGL_INCLUDE_DIR=/usr/include && cmake --build build-rel -j8 && (cd build-rel && QT_QPA_PLATFORM=offscreen ctest --output-on-failure)` → 100 % pass.
- [ ] ASan subset (the Batch D list plus `test_retire_recovery`, `test_c4_privacy`, `test_a2_leading_feff`, `test_restore_undo`) with zero sanitizer lines.
- [ ] CI green on the PR. Tests run only through ctest; nothing touches the real profile or `~/.qttest`.

Ships with the dead-code workstreams in the next release (1.1.6).
