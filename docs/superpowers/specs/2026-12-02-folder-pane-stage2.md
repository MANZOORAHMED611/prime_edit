# Folder pane, Stage 2: the context menu

**Status:** Draft, awaiting Umar's spec gate
**Date:** 2026-12-02 · **Base:** `master` at `116f3c8` (1.2.0) · **tier: T3.** It moves user files to the Trash, renames and creates files, and changes what happens to open tabs whose file disappears.
**fixes_artifact:** prime-edit 1.2.0 (`prime-edit_1.2.0_amd64.deb`, tag `v1.2.0` on `116f3c8`).
**Release:** 1.2.1.

**Carries from the Stage 1 gate (R1-12, measured by Umar on Qt 6.2.4):**
- `QFile::moveToTrash` never falls back to a permanent delete.
- Across filesystems with no usable `$topdir/.Trash-$uid` it fails with EXDEV, leaving the file in place.
- It trashes a symlink as the link itself.
- A dangling symlink fails with ENOENT and nothing is touched.

**Still open from that gate, and settled here:**
- Rename and New never replace an existing entry (§3.3, C2).
- What happens to open tabs when their file is trashed, renamed or deleted, inside or outside PrimeEdit (§3.5, §3.6, C5, C6).
- The rollback wording allows for an emptied Trash (§7).

## 1. Objective

Right-click in the folder pane gives the file operations people expect from VS Code's explorer and Notepad++'s Folder as Workspace:
- New File, New Folder, Rename, Move to Trash;
- Copy Path, Copy Relative Path;
- Open Containing Folder;
- Find in Files.

No operation can destroy data. A trashed item can be restored from the desktop Trash, no name collision replaces an existing entry, and no tab holding unsaved text closes unless the user chooses it.

## 2. Scope

**In 1.2.1**
- The context menu on files, on folders and on the empty area, with F2 (Rename) and Delete (Move to Trash) while the tree has focus.
- Retargeting open documents after a rename, and handling open tabs after a trash.
- Detecting a file that disappears outside PrimeEdit while it is open.

**Out of scope (backlog)**
- Selecting several items at once.
- Moving items by drag-and-drop or cut and paste.
- Undoing an operation from inside PrimeEdit. The Trash is the undo.
- Notifying plugins of renames or deletions, which would change the public plugin API.
- Several root folders.

## 3. Design

### 3.1 The menu
`FileExplorer` sets `Qt::CustomContextMenu` on the tree and builds the menu for the item under the cursor. The item is selected first, so the menu always acts on the visible selection.

| Item under the cursor | Entries |
|---|---|
| File | Open · New File... · New Folder... · Rename... (F2) · Move to Trash... (Delete) · Copy Path · Copy Relative Path · Open Containing Folder · Find in Files... |
| Folder | New File... · New Folder... · Rename... (F2) · Move to Trash... (Delete) · Copy Path · Copy Relative Path · Open in File Manager · Find in Files... |
| Empty area, which stands for the root | New File... · New Folder... · Copy Path · Open in File Manager · Find in Files... · Refresh |

- **Where new items go:** New on a file creates the item in that file's folder. New on a folder creates it inside that folder.
- **The root itself is never renamed or trashed** from the pane, because it is not an item in the tree.
- **Shortcuts:** F2 and Delete are `QAction`s on the tree with `Qt::WidgetWithChildrenShortcut`. They never fire while the editor has focus, so the editor's own Delete is unaffected (tested).
- **Untrusted text:** every dialog, message and status text that shows a name or path is plain text (`UntrustedText`, or `Qt::PlainText` on `QMessageBox`).

### 3.2 Inside the root
**`FileOps::isInsideRoot(root, path)`** is true when `QDir(QFileInfo(path).absolutePath()).canonicalPath()` (the item's **parent folder**, resolved) is equal to, or below on whole path components, `QDir(root).canonicalPath()`.
- The item itself is not resolved. A symlink inside the root that points outside therefore passes, and every operation acts on the link.
- Every operation checks this before acting. A false result refuses with "'%1' is outside the open folder." and touches nothing (C3).

### 3.3 New File, New Folder and Rename (never replace)
- **The dialog:** each asks for a name in a `QInputDialog`, a small dialog rather than inline editing. That keeps validation and errors in one place and testable.
- **Rename's starting text:** the dialog starts with the current name, with the base name selected (the part before the last `.`, unless the name starts with `.`).

**Name rules** (`FileOps::validateName`):
- not empty after trimming;
- not `.` or `..`;
- no `/` and no NUL;
- at most 255 bytes in UTF-8 (NAME_MAX);
- leading and trailing whitespace is kept, as file managers keep it, but a name that is **only** whitespace is refused.

An invalid name keeps the dialog open with the reason shown under the field.

**Never replacing an entry** (C2) is enforced by the system call itself, not by a check that can race:
- **New File:** `open(path, O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0666)`, subject to the umask, then close. The file opens as a **pinned** tab.
- **New Folder:** `mkdir(path, 0777)`, subject to the umask. It is expanded and selected in the tree.
- **Rename:** `renameat2(AT_FDCWD, old, AT_FDCWD, new, RENAME_NOREPLACE)`, called through `syscall(SYS_renameat2, …)`, so it does not depend on the glibc wrapper. Ubuntu 22.04's kernel and glibc support it.
- **EEXIST** from any of these gives "'%1' already exists." and nothing changes.
- **EINVAL** from `renameat2` means the filesystem cannot rename without the risk of replacing (some FUSE and network filesystems). It gives "This file system cannot rename safely; rename it in your file manager." and nothing changes. There is **no** fallback to plain `rename(2)`.
- **A case-only rename** (`a.txt` to `A.txt`) on a case-insensitive filesystem returns EEXIST and is refused with the same message. That is accepted.
- **Any other errno** is reported with `strerror` text, and nothing changes.

**After a successful rename:**
- the tree selects the new name, which `QFileSystemModel` picks up through its watcher;
- every open document at the old path, or below it when a folder is renamed, is retargeted (§3.4);
- the git markers refresh.

### 3.4 Retargeting open documents (rename)
**`DocumentManager::retargetDocuments(oldPath, newPath)`** walks the open documents. A document whose path equals `oldPath`, or starts with `oldPath + '/'`, gets its new path (the same suffix under `newPath`). For each one it:
1. calls `Document::adoptMovedPath(newPath)`. That sets `m_filePath` and emits `filePathChanged`. The text, the undo history, the modified state and the encoding are untouched;
2. moves the watcher entry: removes the old path and adds the new one;
3. replaces the old path with the new one in the recent-files list, if it is there, keeping its position.

`MainWindow`, on `filePathChanged` for a retarget (connected per editor, as Save As does today), for each editor showing the document:
- updates the tab text, icon and tooltip, the window title and the status bar;
- **re-detects the language only when the file extension changed** (`detectedLanguage(doc, newPath)`). A language the user chose by hand is then replaced. That is accepted and listed in Open questions;
- for LSP: `onEditorClosed(editor)`, then `onEditorOpened(editor)`, so the server sees `didClose` for the old URI and `didOpen` for the new one. Consent per project still applies;
- leaves preview state alone. A preview tab stays a preview.

**Sessions and drafts:** `session.json` and drafts store document paths, and the next autosave tick writes the new path. MainWindow requests that write at once, through the existing autosave entry point, so the window in which a crash would restore the old path is no longer than one write. A draft restored with an `originalFilePath` that no longer exists behaves as it does today for a missing original. No format changes.

### 3.5 Move to Trash
- **Confirmation dialog** (`QMessageBox`, plain text):
  - for a file: "Move '%1' to the Trash?";
  - for a folder: "Move the folder '%1' and the %2 items in it to the Trash?";
  - buttons "Move to Trash" (the default, as in VS Code and file managers; the item can be restored) and "Cancel".
  - **Counting a folder's items:** a `QDirIterator` with `Subdirectories` and without `FollowSymlinks`. It stops at 10 000 and then says "more than 10 000 items". The count runs before the dialog shows. A folder this large takes a moment to count, and that is accepted.
- **Dirty-tab check:** if any document under the item has unsaved changes, the dialog adds a line: "%n open file(s) have unsaved changes. Their tabs stay open."
- **The call:** `QFile::moveToTrash(path)`.
  - **On failure nothing changes.** The message is "Could not move '%1' to the Trash: %2.", with the error from Qt. When the cause is EXDEV or no usable Trash, it adds: "PrimeEdit never deletes files permanently; use your file manager if you want to delete it." There is **no** fallback to `QFile::remove` or `QDir::removeRecursively` anywhere in the pane's code (C1).
  - **A dangling symlink** fails with ENOENT. The message is "'%1' is a link to a file that does not exist; it was not moved."
- **Open tabs after a successful trash** (decision for Q2: Notepad++'s Move to Recycle Bin closes the document, and Mohammed's priority is Notepad++ parity):
  - a tab whose document is **unmodified** closes. Its text is in the Trash;
  - a tab whose document is **modified** stays open, is marked missing on disk (§3.6), keeps its text and its draft, and shows the notification "'%1' was moved to the Trash. Its tab stays open with your unsaved changes; Save writes it back.";
  - nothing modified is closed (C5).
- **Afterwards** the git markers refresh.

### 3.6 Files that disappear outside PrimeEdit
Today a deleted open file shows "'%1' was changed by another program" and offers a Reload that can only fail. Instead:
- **Recheck first:** `DocumentManager::onFileChanged` checks for the path. If it is gone, it rechecks once after **250 ms**, because a program that saves by writing a temporary file and renaming it leaves the path briefly absent.
  - If the path is back, this is the existing change flow (the reload bar).
  - If it is still gone, `fileMissing(path)` is emitted, and the old path is removed from the watcher.
- **MainWindow on `fileMissing`:** for the document at that path it shows the bar "'%1' no longer exists on disk." (Notepad++ asks the same question). The buttons are "Keep" and "Close". A background tab gets the bar when it is activated, as the reload bar does.
  - **Keep:** `Document::markMissingOnDisk()` makes `isModified()` true (a flag like `m_formatDirty`), so the tab shows as modified, a draft is written, and closing it asks to save. This pins a preview tab, through the C3 hook of Stage 1. Save writes the file back to its path, re-adds it to the watcher, and clears the flag.
  - **Close:** an unmodified document closes. A modified one goes through `closeTab`, which asks.
  - **A rename made by another program** looks the same as a deletion, because the new path cannot be known. That is accepted.
- **Missing from the start:** a file that is gone when PrimeEdit starts is outside this flow; session restore already reports it.
- **Trash done inside PrimeEdit:** §3.5 handles that case directly. The watcher event that follows is ignored for documents that are already closed or already marked missing.

### 3.7 Copy Path, Copy Relative Path, Open Containing Folder, Find in Files
- **Copy Path:** copies the item's absolute path, as the pane shows it, to `QGuiApplication::clipboard()`.
- **Copy Relative Path:** copies the path relative to the root, using `/`. For the root itself the entry is absent.
- **Open Containing Folder** (files): a new overload, `MainWindow::openContainingFolder(const QString &path)`, opens the parent folder through `QDesktopServices::openUrl`. The existing no-argument version calls it with the current document's path.
- **Open in File Manager** (folders and the root): opens the folder itself the same way.
- **Find in Files...:** opens the Find in Files tab with its directory field set to the folder, or to the file's parent. This needs a new `SearchDialog::setDirectory(const QString &)`, which sets `m_directoryEdit`. The search text keeps its current value.

## 4. Architecture

| Layer | Where | Change |
|---|---|---|
| core | `src/core/fileops.{h,cpp}` (new) | Pure functions with no QObject and no UI types: `validateName`, `isInsideRoot`, `createFile`, `createFolder`, `renameNoReplace`, `moveToTrash` (a wrapper that returns the errno and Qt's message), `countEntries(path, cap)`. Each returns `FileOpResult {bool ok; int error; QString message}`. Unit-tested on their own. |
| core | `Document` | `adoptMovedPath(newPath)`, `markMissingOnDisk()`, `isMissingOnDisk()`. The missing flag feeds `isModified()` and is cleared by a successful save. |
| core | `DocumentManager` | `retargetDocuments(old, new)` (watcher and recent files); the 250 ms missing recheck; the signal `fileMissing(path)`. |
| ui | `FileExplorer` | The context menu, the F2 and Delete actions, the dialogs, and calls into `FileOps`. It emits `fileOperationDone(kind, oldPath, newPath)` so MainWindow can retarget and close tabs; FileExplorer never touches tabs. |
| ui | `MainWindow` (a new `src/ui/mainwindow_fileops.cpp`) | Handles `fileOperationDone` and `fileMissing`: tabs, title, language, LSP close and reopen, the trash tab rule, the missing bar, the immediate session write. Also `openContainingFolder(path)` and Find in Files with a directory. |
| ui | `SearchDialog` | `setDirectory`. |

**Data flow:**
- **Rename:** the user acts in FileExplorer. `FileOps::renameNoReplace` runs. If it succeeds, `DocumentManager::retargetDocuments` runs, then `fileOperationDone(Rename, old, new)` reaches MainWindow, which updates the UI.
- **Trash:** the same path, but MainWindow closes unmodified tabs and marks modified ones missing.
- **Disappearance outside PrimeEdit:** the watcher fires, the 250 ms recheck runs, `fileMissing` is emitted, and MainWindow shows the bar.

No stored format changes. No plugin API changes.

## 5. Contracts

- **C1.** Nothing in the folder pane, `FileOps` or `mainwindow_fileops.cpp` deletes permanently. Move to Trash moves the item to the Trash or changes nothing. The pane's code calls no `QFile::remove`, `QDir::removeRecursively`, `unlink` or `rmdir`. This is checked by a source test, `test_s2_no_permanent_delete`, that greps those files.
- **C2.** New File, New Folder and Rename never replace an existing entry, including one created between the dialog and the call, and including a dangling symlink of the same name.
- **C3.** Every operation acts only on items whose parent folder resolves inside the root. A symlink is acted on as a link, never as its target.
- **C4.** A rename keeps every open document under the old path open, with its text, undo history, modified state and cursor. Its path, tab, title and LSP registration follow the new name.
- **C5.** No tab with unsaved changes is closed by an operation or by a disappearance unless the user chooses it.
- **C6.** A missing file is never "reloaded". The user gets Keep or Close. Keep protects the text as unsaved changes.
- **C7.** Every name or path shown in a dialog or message is plain text.

## 6. Test strategy

All tests run through ctest, offscreen, and are written failing first. Trash tests set `XDG_DATA_HOME` inside the test HOME, which ctest already isolates.

- **T1** (`test_s2_fileops`, core): unit tests for `FileOps`.
  - `validateName`: every rule, including 255 and 256 bytes in multi-byte UTF-8.
  - `isInsideRoot`: inside; outside; `..` segments; a symlinked root; a link inside pointing out, which passes; a sibling folder `root2`, which fails.
  - `createFile`/`createFolder`: EEXIST on an existing file, folder and dangling symlink.
  - `renameNoReplace`: EEXIST when the target exists, including a target created right before the call by a hook in the test. A symlink is renamed and its target is unchanged.
  - `moveToTrash`: a file lands in `$XDG_DATA_HOME/Trash/files` with a `.trashinfo`. A folder works too. A dangling symlink gives ENOENT with nothing touched. With the Trash made unusable (`$XDG_DATA_HOME/Trash` replaced by a regular file), the call fails and the item is still there.
  - `countEntries`: the cap works, and symlinked folders are not followed.
- **T2** (`test_s2_menu`, ui):
  - the entries for a file, a folder and the empty area;
  - F2 and Delete act in the tree, and Delete in the editor deletes text and trashes nothing;
  - New File opens a pinned tab;
  - an invalid name keeps the dialog open with the reason;
  - EEXIST shows the message and changes nothing.
- **T3** (`test_s2_rename`):
  - renaming a closed file;
  - an open clean file, which keeps the same tab with an updated title;
  - an open modified file: undo still works, it stays modified, and the cursor is unchanged;
  - a folder with two open files inside, both retargeted;
  - an extension change re-detects the language, and a name-only change keeps it;
  - LSP: a fake bridge records `didClose` for the old URI and `didOpen` for the new one;
  - the recent-files entry is replaced in place;
  - after the immediate session write, `session.json` names the new path;
  - a preview tab stays a preview;
  - a refusal leaves every tab unchanged.
- **T4** (`test_s2_trash`):
  - Cancel changes nothing;
  - a file with no tab, and a file with a clean tab, whose tab closes;
  - a file with a modified tab: the tab stays, is marked missing and modified, and the notification shows;
  - a folder: the count text, the dirty-tab line, the tabs handled per rule;
  - failure: an unusable Trash leaves the item, its tabs and the tree as they were, and shows the error with the "never deletes permanently" line;
  - a dangling symlink gives its message;
  - a symlink is trashed and its target and the target's tab stay.
- **T5** (`test_s2_missing`):
  - another process deletes an open clean file: after 250 ms the bar shows "no longer exists"; **Keep** makes the tab modified, writes a draft, and Close then asks; **Close** closes the tab;
  - an atomic replace (write a temporary file, then rename it over the path) shows the reload bar, not the missing bar;
  - a file deleted and put back within 250 ms shows no missing bar;
  - Save on a kept missing document writes the file, re-adds it to the watcher, and clears the flag.
- **T6** (`test_s2_menu`):
  - Copy Path and Copy Relative Path, checked on the clipboard;
  - Open Containing Folder and Open in File Manager, captured with `QDesktopServices::setUrlHandler("file", …)` so no file manager opens;
  - Find in Files sets the directory field to the folder or the file's parent.
- **T7** (`test_s2_no_permanent_delete`): the C1 source check.
- **Release:** the full ctest suite; the touched suites under ASan with 0 sanitizer lines; offscreen `grab()` screenshots of the menu on a file and of the trash confirmation, in both themes.

## 7. Blast radius and rollback

**New**
- `src/core/fileops.{h,cpp}`
- `src/ui/mainwindow_fileops.cpp`
- `Document::adoptMovedPath`, `markMissingOnDisk` and `isMissingOnDisk`
- `DocumentManager::retargetDocuments` and `fileMissing`
- `SearchDialog::setDirectory`
- the `openContainingFolder(path)` overload

**Changed**
- `FileExplorer` (the menu and actions)
- `DocumentManager::onFileChanged` (the missing recheck; changed files behave as before)
- `MainWindow`'s handling of external changes (`fileMissing`)
- `html-docs/guide.html`

**Behaviour change outside the pane:** a file deleted outside PrimeEdit now gets the Keep or Close bar instead of a Reload that fails (§3.6). It is visible to every user, folder pane or not, and is listed in the release notes.

**Not touched:** session and draft formats, the plugin API, Save As, and the Stage 1 preview rules.

**Rollback**
- Revert the merge and ship 1.2.0 again.
- No stored format changed, so no clean-up is needed. A document marked missing is an ordinary modified document in its draft.
- **Files already moved to the Trash** stay there. Users restore them from the desktop Trash (file manager, or `~/.local/share/Trash`) **as long as the Trash still holds them**. A desktop that empties the Trash automatically after some days, or a user who empties it, makes those items unrecoverable by any rollback. The confirmation dialog is the only protection against that, and it is accepted.
- Renames cannot be undone by a rollback. They are ordinary renames that the user can reverse in a file manager.

## 8. Open questions

1. **Trash of a file with an unmodified open tab:** this spec closes the tab, as Notepad++ does. VS Code keeps it open, marked deleted. Default: Notepad++.
2. **Language after a rename:** re-detect only when the extension changes, even over a language the user chose by hand. Default: yes. Tracking a manual choice is backlog.
3. **The default button in the trash confirmation:** Move to Trash (VS Code, file managers) or Cancel. Default: Move to Trash, because the item can be restored.

## 9. Tasks and definition of done

**Branches** are stacked on `master` 116f3c8. Every brief carries `spec_verdict: docs/superpowers/specs/2026-12-02-folder-pane-stage2.md — Umar round N, verdict: approve`.

| Task | Owner | Branch | Content | Depends on |
|---|---|---|---|---|
| S1 | Uthman (core) | `feat/s1-fileops-core` | §3.2, §3.3 system calls, §3.4 core (`adoptMovedPath`, `retargetDocuments`), §3.5 `moveToTrash` and `countEntries`, §3.6 core (`markMissingOnDisk`, the 250 ms recheck, `fileMissing`). Tests T1, T7, and T5's core parts (the signal, the recheck timing, the flag). | none |
| S2 | Ali (UI) | `feat/s2-fileops-ui` | §3.1 menu and shortcuts, §3.3 dialogs, §3.4 UI retarget and LSP, §3.5 dialog and tab rule, §3.6 bar, §3.7. Tests T2, T3, T4, T5 (UI), T6. Guide section and screenshots. | S1 |

**DoD for every task**
1. New tests fail first, and the PR shows that output.
2. The full Release ctest suite passes.
3. ASan/UBSan (`-g1`) passes over the task's suites plus `test_f1_folderpane|test_f2_|test_f3_preview|test_t1_10_session_autosave|test_restore_safety`, with 0 sanitizer lines.
4. `tools/check_function_length.py --base origin/master` reports OK, and every touched function is under 50 lines.
5. Each contract the task touches is cited with the test that proves it.
6. Tests run only through ctest; offscreen only; never touch the user's PrimeEdit dirs or `~/.qttest`; build trees deleted at the end.
7. **No test ever moves anything to the real Trash:** `XDG_DATA_HOME` is always inside the test HOME, and each Trash test asserts that before acting.
8. Nothing is merged; the PR is the end.

**Release (orchestrator):**
- combined ctest and ASan on the stack tip;
- Umar's output gate on each PR;
- CI green;
- merge in order;
- a release PR for 1.2.1;
- the tag, the `.deb`, the GitHub release, and the checksum check.
