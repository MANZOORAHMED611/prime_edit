# Folder pane, Stage 2: the context menu

**Status:** Approved (Umar round 2, scoped re-check; R2-1 to R2-3 applied as notes)
**Date:** 2026-12-02 · **Base:** `master` at `116f3c8` (1.2.0) · **tier: T3.** It moves user files to the Trash, renames and creates files, and changes what happens to open tabs whose file disappears.
**fixes_artifact:** prime-edit 1.2.0 (`prime-edit_1.2.0_amd64.deb`, tag `v1.2.0` on `116f3c8`).
**Release:** 1.2.1.

**Carries from the Stage 1 gate (R1-12, measured by Umar on Qt 6.2.4):**
- `QFile::moveToTrash` never falls back to a permanent delete.
- **But** when the Trash cannot be set up, it returns *true* after moving the item into `<cwd>/files/` (Stage 2 round 1, R1-1). §3.5 guards against this.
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
- **Shortcuts:** F2 and Delete are handled in the tree's existing event filter (fileexplorer.cpp:269-280).
  - The filter accepts `QEvent::ShortcutOverride` for those two keys while the tree has focus, and acts on the following KeyPress.
  - A `QAction` would not work for F2: its shortcut is ambiguous with MainWindow's window-level F2 (Rename Symbol, mainwindow.cpp:683), so neither fires (R1-6, measured).
  - With the editor focused, F2 is still Rename Symbol and Delete still deletes text (tested).
- **Untrusted text:** every dialog, message and status text that shows a name or path is plain text (`UntrustedText`, or `Qt::PlainText` on `QMessageBox`).

### 3.2 Inside the root
**`FileOps::isInsideRoot(root, path)`** is true when `QDir(QFileInfo(path).absolutePath()).canonicalPath()` (the item's **parent folder**, resolved) is equal to, or below on whole path components, `QDir(root).canonicalPath()`.
- If either canonical path is **empty**, because the folder no longer exists, the result is false (R1-13).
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
- the tree selects the new name, which `QFileSystemModel` picks up through its watcher. If the name is hidden from the tree (a dot file, or filtered out by the filter box), a status note says so: "'%1' was created; it is hidden by the filter or as a dot file." (R1-13);
- the open documents collected before the call are retargeted (§3.4);
- the git markers refresh.

### 3.4 Retargeting open documents (rename)
**Collect first, by identity (R1-2).** Documents keep the path they were opened with (a symlinked spelling, Open Recent), so a string match would miss some. **Before** any rename or trash, MainWindow calls `DocumentManager::documentsUnder(itemPath)`:
- **What it returns:** every open document whose file is the item itself or lies below it.
- **How it decides (R2-1):** the item's identity is `(st_dev, st_ino)` from `lstat`. For each prefix of the document's **own spelled path**, the file itself included, both `lstat` and `stat` are taken. The document matches when either equals the item's identity. The suffix is the part after the first matching prefix.
  - So a document opened as `root/link/x` matches a rename of `root/real`, because `stat` of `root/link` equals `lstat` of `root/real`.
  - A trash of the link `root/link` leaves documents opened as `root/real/x` alone, because no prefix of theirs is the link itself.
- **Documents that do not exist on disk** (missing, untitled) are skipped.
- **For each document** it records the path suffix below the item, in the document's own spelling.

**The order is always:** collect, then the FileOps call, then on success the retarget (or the trash rule in §3.5). On failure nothing is touched.

**After the call, only displaced documents are acted on (S1 gate G-1).** Identity also matches other hard links and bind-mount spellings of the same file. So after a successful call, retargeting (§3.4) and the trash tab rule (§3.5) apply only to collected documents whose **own spelled path no longer exists** (`lstat` of `filePath()` fails). The helper is `DocumentManager::displacedDocuments`. A document whose path still exists is left completely untouched: no retarget, no close, no missing mark.

**Retargeting.** `DocumentManager::retargetDocuments(list, newItemPath)` gives each collected document its new path, `newItemPath` + its suffix, and moves **every path-keyed state** (R1-7):
1. `Document::adoptMovedPath(newPath)`: sets `m_filePath`. The text, undo history, modified state, encoding and cursor are untouched;
2. the file watcher: removes the old path and adds the new one;
3. `m_ownSaves`: re-keys a pending own-save record so the next watcher event is still recognised;
4. the recent-files list: replaces the old path with the new one in place.

**One trigger for the UI (R1-7).** After the retarget, FileExplorer's request returns to MainWindow (`mainwindow_fileops.cpp`), which updates the UI directly, as Save As does. `filePathChanged` is emitted only for the Stage 1 reveal. For each view of each retargeted document, in both panes:
- updates the tab text, icon and tooltip, the window title and the status bar;
- moves `m_pendingReloads` from the old path to the new one, and the reload bar's `reloadPath` property if it names the old path;
- **re-detects the language only when the extension changed** (`detectedLanguage(doc, newPath)`). A language the user chose by hand is then replaced; that is accepted (Q2);
- **LSP is reopened once per document:**
  - if the language changed, `setLanguage` already closes and reopens it through `onDocumentLanguageChanged` (lspbridge.cpp:305-322);
  - otherwise MainWindow calls `onEditorClosed` and `onEditorOpened` once, for the document's first editor;
- leaves preview state alone. A preview tab stays a preview.

**Sessions and drafts.** Right after any rename, trash or Keep (R1-9), MainWindow runs:
```cpp
if (sessionAutosaveActive()) {
    Session::instance().save(this);
    backupDrafts();
}
```
`session.json` and the drafts then carry the new paths at once. A draft restored with an `originalFilePath` that no longer exists behaves as it does today for a missing original. No format changes.

### 3.5 Move to Trash
**Confirmation** (`QMessageBox`, plain text). Buttons "Move to Trash" (the default; Q3 agreed) and "Cancel".
- **For a file:** "Move '%1' to the Trash?"
- **For a folder:** "Move the folder '%1' and the %2 items in it to the Trash?"
  - The count uses `QDirIterator` with `AllEntries | Hidden | System | NoDotAndDotDot`, `Subdirectories`, and no `FollowSymlinks`.
  - It stops at 10 000 and then says "more than 10 000 items" (R1-12).
- **For a symlink**, to a file or a folder: "Move the link '%1' to the Trash? Its target is not touched." with no count (R1-12).
- **Unsaved changes:** if any collected document (§3.4) has unsaved changes, the dialog adds "%n open file(s) have unsaved changes. Their tabs stay open."

**`FileOps::moveToTrash(path)`: the Trash must really receive the item (R1-1).**
1. **Resolve the Trash** with the freedesktop algorithm Qt 6.2.4 uses:
   - if the item is on the same device as HOME, as Qt does (R2-3), the Trash is `$XDG_DATA_HOME/Trash` (default `~/.local/share/Trash`);
   - otherwise find `$topdir`, the item's mount point (walk up until `st_dev` changes). The Trash is then `$topdir/.Trash/$uid` if `$topdir/.Trash` is a real folder (not a symlink) with the sticky bit; otherwise `$topdir/.Trash-$uid`.
2. **Check it before acting.**
   - The Trash folder and its `files/` and `info/` subfolders must each be a real folder that is writable, or be absent with a writable parent so they can be created.
   - If not, **refuse** with "Could not move '%1' to the Trash: there is no usable Trash for this location. PrimeEdit never deletes files permanently; use your file manager if you want to delete it." Nothing changes.
3. **Classify the cases errno cannot tell apart** with FileOps' own checks:
   - a dangling symlink (`lstat` succeeds and `stat` fails) is refused with "'%1' is a link to a file that does not exist; it was not moved.";
   - an item whose device differs from the resolved Trash's device is refused with the no-usable-Trash message.
4. **Call the member `QFile::moveToTrash()`.** If it returns false: report "Could not move '%1' to the Trash: %2." with Qt's `errorString()`. Nothing changes.
5. **Postcondition.** On true, the **canonical** parent folder of `fileName()` must equal the canonical `<resolved Trash>/files` (R2-3: a symlinked or non-clean `XDG_DATA_HOME` must not cause a false failure). If it does not, the item went somewhere else, such as `<cwd>/files/`:
   - move it back with `renameat2(…, RENAME_NOREPLACE)`;
   - remove the `.trashinfo` this call wrote. That is the **one** permitted removal in the pane's code: a metadata file that did not exist before the call, at `<dir>/info/<basename>.trashinfo`, next to the stray `files/`;
   - report failure.

   If the move back fails, the message names exactly where the item now is, so the user can find it. Nothing is ever deleted.

**Open tabs after a successful trash** (only displaced documents, see §3.4). Q1 agreed: Notepad++'s Move to Recycle Bin closes the document. Every view of every collected document is handled, iterating over a snapshot of `QPointer<Editor>` (R1-10):
- **A document without unsaved changes:** all its views close. Its text is in the Trash.
- **A document with unsaved changes:** its views stay open. It is marked missing on disk (§3.6), which removes its watch (R1-5) and keeps its text and draft. The notification depends on whether the file's folder still exists:
  - if it does: "'%1' was moved to the Trash. Its tab stays open with your unsaved changes; Save writes it back.";
  - if the folder was trashed with it: "…Its tab stays open with your unsaved changes; use Save As to keep them." (R1-5).
- **Nothing with unsaved changes is closed** (C5).

**Afterwards** the git markers refresh.

### 3.6 Files that disappear outside PrimeEdit
Today a deleted open file shows "'%1' was changed by another program" and offers a Reload that can only fail. Instead:

**How a disappearance is noticed:**
- **Watcher events.** When `DocumentManager::onFileChanged` finds the path gone, it rechecks once after **250 ms**, because a program that saves by writing a temporary file and renaming it leaves the path briefly absent.
- **Focus and tab activation (R1-3).** The watcher emits nothing when a parent folder is renamed or trashed (measured), so this is a second route, matching Notepad++, which checks its files when it regains focus. On `QGuiApplication::applicationStateChanged(Qt::ApplicationActive)` and on every tab activation, MainWindow `stat`s each open document that has a path and is not already marked missing. A missing one enters the same 250 ms recheck.
- **After the recheck:** if the path is back, a **watcher** event goes on to the existing change flow (the reload bar); a **focus or activation** check that finds it back does nothing (R2-2), so a brief stat failure never shows a false "changed by another program" bar. If it is still gone, `fileMissing(path)` is emitted. Documents already closed or already marked missing (for example by §3.5) are ignored.

**MainWindow on `fileMissing`:** shows the bar "'%1' no longer exists on disk." with "Keep" and "Close". A background tab gets the bar when it is activated, as the reload bar does.

**Keep:**
- **A normal document:** `Document::markMissingOnDisk()` sets a flag that makes `isModified()` true, so the tab shows as modified, a draft is written (the call in §3.4), and closing it asks to save. It also **removes the path from the watcher** (R1-5). This pins a preview tab through the Stage 1 hook. Pinning **does not** add a missing file to Open Recent (R1-13).
  - **Save writes the file back to its path.** It removes and re-adds the watch, so the watch follows the new inode, and clears the flag.
  - **If the parent folder is gone**, Save fails with the normal save-failure message and keeps the text. Save As remains available.
- **A partial view (`isPartialView()`) or a read-only document (R1-4, R2-2):** Keep sets `isMissingOnDisk()`, which deduplicates the bar and removes the watch, but for these documents the flag does **not** feed `isModified()` or drafts, so they are never cached. The bar instead says "'%1' no longer exists on disk. This view cannot be saved back; use Save As to keep a copy." where Save As is allowed, and leaves out the Save As advice where it is not.

**Close:** an unmodified document closes, every view of it. A modified one goes through `closeTab`, which asks.

**A rename made by another program** looks the same as a deletion, because the new path cannot be known. That is accepted.

**A file that is already missing at startup** is outside this flow; session restore already reports it.

### 3.7 Copy Path, Copy Relative Path, Open Containing Folder, Find in Files
- **Copy Path:** copies the item's absolute path, as the pane shows it, to `QGuiApplication::clipboard()`.
- **Copy Relative Path:** copies the path relative to the root, using `/`. For the root itself the entry is absent.
- **Open Containing Folder** (files): a new overload, `MainWindow::openContainingFolder(const QString &path)`, opens the parent folder through `QDesktopServices::openUrl`. The existing no-argument version calls it with the current document's path.
- **Open in File Manager** (folders and the root): opens the folder itself the same way.
- **Find in Files...:** opens the Find in Files tab with its directory field set to the folder, or to the file's parent. This needs a new `SearchDialog::setDirectory(const QString &)`, which sets `m_directoryEdit`. The search text keeps its current value.

## 4. Architecture

| Layer | Where | Change |
|---|---|---|
| core | `src/core/fileops.{h,cpp}` (new) | Pure functions, with no QObject and no UI types: `validateName`, `isInsideRoot`, `createFile`, `createFolder`, `renameNoReplace`, `resolveTrash(path)`, `moveToTrash(path)` (the five steps of §3.5), `countEntries(path, cap)`. Each returns `FileOpResult {bool ok; FileOpError kind; QString message; QString finalPath}`; `kind` comes from FileOps' own checks, never from errno after a Qt call. Unit-tested on their own. |
| core | `Document` | `adoptMovedPath(newPath)`, `markMissingOnDisk()`, `isMissingOnDisk()`. The missing flag is set for every kept document. It feeds `isModified()` and drafts only for documents that are neither partial views nor read-only, and a successful save clears it. |
| core | `DocumentManager` | `documentsUnder(itemPath)` (by identity); `retargetDocuments(list, newItemPath)` (watcher, `m_ownSaves`, recent files); the 250 ms missing recheck; `checkMissing(Document*)`, for the focus and activation route; the signal `fileMissing(path)`; watch removal for missing documents. |
| ui | `FileExplorer` | The context menu, F2 and Delete through the event filter, the dialogs. It asks MainWindow to perform each operation through a request signal carrying the kind and paths, because MainWindow owns the collect-call-apply order. FileExplorer never touches tabs. |
| ui | `MainWindow` (new `src/ui/mainwindow_fileops.cpp`) | Runs each operation: collect, the FileOps call, then retarget or the tab rule. Handles the UI updates, `m_pendingReloads` and the reload bar, the language, the single LSP reopen, the missing bar and Keep, the focus and activation checks, the immediate session and draft write. Also `openContainingFolder(path)` and Find in Files with a directory. |
| ui | `SearchDialog` | `setDirectory`. |

**Data flow:**
- **Rename or trash:** FileExplorer sends a request to MainWindow, which calls `documentsUnder`, then FileOps. If that succeeds, it calls `retargetDocuments` and updates the UI, or applies the trash tab rule, then saves the session and drafts.
- **Disappearance outside PrimeEdit:** a watcher event, window focus or tab activation leads to the 250 ms recheck, then `fileMissing`, then the bar.

No stored format changes. No plugin API changes.

## 5. Contracts

- **C1.** Nothing in `fileops.cpp`, `fileexplorer.cpp` or `mainwindow_fileops.cpp` deletes or replaces a user's file.
  - Move to Trash puts the item in the resolved Trash, or puts it back where it was, or (if even that fails) reports exactly where it is.
  - **The permitted calls:** the only rename is `renameat2(RENAME_NOREPLACE)` inside FileOps, and the only removal is the stray `.trashinfo` described in §3.5 step 5.
  - **The source test** (`test_s2_no_permanent_delete`) strips comments, then greps those files for:
    - `remove(`, `removeRecursively`, `rmdir`, `rmpath`, `unlink`, `unlinkat`, `std::filesystem::remove`;
    - `rename(` other than `renameat2`, `QFile::rename`, `RENAME_EXCHANGE`, `O_TRUNC`.

    It allows only the two permitted calls, each marked and counted (R1-11).
- **C2.** New File, New Folder and Rename never replace an existing entry, including one created between the dialog and the call, and including a dangling symlink of the same name.
- **C3.** Every operation acts only on items whose parent folder resolves inside the root. A symlink is acted on as a link, never as its target.
- **C4.** A rename keeps every open document under the item open, whatever path spelling it was opened with, together with its text, undo history, modified state and cursor. Its path, tab, title, pending reload, language and single LSP registration follow the new name.
- **C5.** No tab with unsaved changes is closed by an operation or by a disappearance unless the user chooses it. This holds in both panes.
- **C6.** A missing file is never "reloaded". The user gets Keep or Close. For a normal document, Keep protects the text as unsaved changes; partial views and read-only documents are never cached.
- **C7.** Every name or path shown in a dialog or message is plain text.
- **C8.** After a successful Move to Trash, the item is inside the desktop Trash that the file manager shows, never anywhere else.

## 6. Test strategy

All tests run through ctest, offscreen, and are written failing first.

**Trash isolation (R1-8).** Every Trash test meets all of these:
- its fixtures live inside the test HOME;
- its suite runs with `TMPDIR` inside HOME (as `tests/regression/CMakeLists.txt:97` does);
- its working directory is inside HOME;
- before acting, it asserts that `XDG_DATA_HOME` is under HOME **and** that the fixture's `st_dev` equals HOME's.

No test can reach the real `~/.local/share/Trash` or `/tmp/.Trash-$uid`.

- **T1** (`test_s2_fileops`, core): unit tests for `FileOps`.
  - **`validateName`:** every rule, including 255 and 256 bytes in multi-byte UTF-8.
  - **`isInsideRoot`:** inside; outside; `..` segments; a symlinked root; a link inside pointing out, which passes; a sibling folder `root2`, which fails; a parent folder that no longer exists, which fails.
  - **`createFile` and `createFolder`:** EEXIST on an existing file, folder and dangling symlink.
  - **`renameNoReplace`:** EEXIST when the target exists, including a target created by a hook right before the call. A symlink is renamed and its target is unchanged.
  - **`resolveTrash`:** the home device gives `$XDG_DATA_HOME/Trash`; the `.Trash/$uid` and `.Trash-$uid` rules on a second device are covered where the test can create one, and otherwise by injecting the device ids.
  - **`moveToTrash`:**
    - a file and a folder land in `<trash>/files` with a `.trashinfo`;
    - a dangling symlink is refused with its message and nothing touched;
    - **with `$XDG_DATA_HOME/Trash` a regular file**, the call is refused, the item is still in place, and the cwd (inside HOME) gets no `files/` or `info/` (R1-1);
    - **the postcondition:** with Qt made to report a different `fileName()` through a test seam, the item is moved back, the stray `.trashinfo` is removed, and failure is reported;
    - with `XDG_DATA_HOME` reached through a symlink inside the test HOME, a trash succeeds (R2-3).
  - **`countEntries`:** the cap; hidden files and `.git` are counted; symlinked folders are not followed.
  - **`documentsUnder`:** (a) a document opened via `root/link/x` is found for `root/real`; (b) a document opened via `root/real/x` is not found for `root/link` (R2-1).
- **T2** (`test_s2_menu`, ui):
  - the entries for a file, a folder and the empty area;
  - **F2 in the tree** opens Rename and does not run Rename Symbol; **F2 in the editor** still runs Rename Symbol;
  - Delete in the tree opens the trash dialog; Delete in the editor deletes text and trashes nothing;
  - New File opens a pinned tab;
  - an invalid name keeps the dialog open with the reason;
  - EEXIST shows the message and changes nothing;
  - a new dot file shows the hidden note.
- **T3** (`test_s2_rename`):
  - a closed file;
  - an open clean file, which keeps the same tab with an updated title;
  - an open modified file: undo still works, it stays modified, and the cursor is unchanged;
  - a folder with two open files inside, both retargeted;
  - **a file opened through a symlinked folder path, renamed through the pane's real path,** is retargeted (R1-2);
  - an extension change re-detects the language with **exactly one** `didClose` and one `didOpen`, and a name-only change gives exactly one of each (fake bridge);
  - a pending reload bar on the old path moves to the new path;
  - a rename right after a save shows no false reload bar (`m_ownSaves`) (R1-7);
  - the recent-files entry is replaced in place;
  - `session.json` names the new path right after the rename;
  - a preview tab stays a preview;
  - the same document in both panes: both views update;
  - a refusal leaves every tab unchanged.
- **T4** (`test_s2_trash`):
  - Cancel changes nothing;
  - a file with no tab, and a file with a clean tab, whose tab closes;
  - a clean document shown in **both panes**: both views close, and pane 2 is not left broken (R1-10);
  - a file with a modified tab: the tab stays, is marked missing and modified, its watch is removed, and the notification shows;
  - a folder: the count text (including dot files), the unsaved-changes line, and the tabs handled per rule;
  - **Save after a folder trash** reports the failure and keeps the text. Recreating the folder and saving works, and an external change afterwards shows the reload bar (R1-5);
  - a file opened through a symlinked path is trashed through the pane (R1-2);
  - a link to a folder gets the link message with no count, and its target and the target's tabs are untouched;
  - failure (no usable Trash) leaves the item, its tabs and the tree as they were, and shows the "never deletes permanently" line.
- **T5** (`test_s2_missing`):
  - another process deletes an open clean file: after 250 ms the bar shows "no longer exists";
    - **Keep** makes the tab modified, writes a draft, removes the watch, adds nothing to Open Recent, and Close then asks;
    - **Close** closes it;
  - **another process renames the open file's parent folder:** after the window regains focus, or the tab is activated, the bar appears (R1-3);
  - an atomic replace (a temporary file renamed over the path) shows the reload bar, not the missing bar;
  - a file deleted and put back within 250 ms shows no missing bar;
  - Save on a kept missing document writes the file, re-adds the watch and clears the flag;
  - refocusing the window after Keep on a partial view shows no second bar, and a stat failure on focus that is back within 250 ms shows no bar (R2-2);
  - **a partial (large-file) view and a read-only document** going missing: Keep leaves them unflagged and uncached, with the Save As wording where it applies (R1-4).
- **T6** (`test_s2_menu`):
  - Copy Path and Copy Relative Path, checked on the clipboard;
  - Open Containing Folder and Open in File Manager, captured with `QDesktopServices::setUrlHandler("file", …)`;
  - Find in Files sets the directory field.
- **T7** (`test_s2_no_permanent_delete`): the C1 source check.
- **Release:**
  - the full ctest suite;
  - the touched suites under ASan, with 0 sanitizer lines;
  - offscreen `grab()` screenshots of the menu on a file and of the trash confirmation, in both themes.

## 7. Blast radius and rollback

**New**
- `src/core/fileops.{h,cpp}`
- `src/ui/mainwindow_fileops.cpp`
- `Document::adoptMovedPath`, `markMissingOnDisk` and `isMissingOnDisk`
- `DocumentManager::documentsUnder`, `retargetDocuments`, `checkMissing` and `fileMissing`
- `SearchDialog::setDirectory`
- the `openContainingFolder(path)` overload

**Changed**
- `FileExplorer` (the menu and actions)
- `DocumentManager::onFileChanged` (the missing recheck; changed files behave as before)
- **Path-keyed state moved on rename:** the watcher, `DocumentManager::m_ownSaves`, recent files, `MainWindow::m_pendingReloads` and the reload bar's `reloadPath`; sessions and drafts through the immediate write
- `MainWindow`'s handling of external changes (`fileMissing`), plus a stat of the open documents on window focus and on tab activation
- `tests/feature/CMakeLists.txt` and `tests/validation/CMakeLists.txt`: `TMPDIR` inside the test HOME, as the regression suites already have
- `html-docs/guide.html`

**Behaviour change outside the pane:** a file deleted outside PrimeEdit, or whose folder was renamed or trashed, now gets the Keep or Close bar instead of a Reload that fails (§3.6). It is visible to every user, folder pane or not, and is listed in the release notes.

**Not touched:** session and draft formats, the plugin API, Save As, and the Stage 1 preview rules.

**Rollback**
- Revert the merge and ship 1.2.0 again.
- No stored format changed, so no clean-up is needed. A document marked missing is an ordinary modified document in its draft.
- **Files already moved to the Trash** stay there. Users restore them from the desktop Trash (file manager, or `~/.local/share/Trash`) **as long as the Trash still holds them**. A desktop that empties the Trash automatically after some days, or a user who empties it, makes those items unrecoverable by any rollback. The confirmation dialog is the only protection against that, and it is accepted.
- Renames cannot be undone by a rollback. They are ordinary renames that the user can reverse in a file manager.

## 8. Open questions

All three are settled. Umar agreed with each default in round 1, on the condition that R1-1 is fixed, and it is (§3.5 steps 1-5, C8).
1. **Trash closes an unmodified tab,** as Notepad++ does.
2. **The language is re-detected only when the extension changes,** with a single LSP reopen.
3. **"Move to Trash" is the default button.**

## 9. Tasks and definition of done

**Branches** are stacked on `master` 116f3c8. Every brief carries `spec_verdict: docs/superpowers/specs/2026-12-02-folder-pane-stage2.md — Umar round N, verdict: approve`.

| Task | Owner | Branch | Content | Depends on |
|---|---|---|---|---|
| S1 | Uthman (core) | `feat/s1-fileops-core` | §3.2, §3.3 system calls, §3.4 core (`documentsUnder`, `adoptMovedPath`, `retargetDocuments` with watcher, `m_ownSaves` and recent files), §3.5 `resolveTrash`, `moveToTrash` (steps 1-5) and `countEntries`, §3.6 core (`markMissingOnDisk` with its partial and read-only refusal, watch removal, the 250 ms recheck, `checkMissing`, `fileMissing`). The `TMPDIR` change in the feature and validation CMake files. Tests T1, T7, and T5's core parts. | none |
| S2 | Ali (UI) | `feat/s2-fileops-ui` | §3.1 menu and shortcuts, §3.3 dialogs, §3.4 UI retarget and LSP, §3.5 dialog and tab rule, §3.6 bar, §3.7. Tests T2, T3, T4, T5 (UI), T6. Guide section and screenshots. | S1 |

**DoD for every task**
1. New tests fail first, and the PR shows that output.
2. The full Release ctest suite passes.
3. ASan/UBSan (`-g1`) passes over the task's suites plus `test_f1_folderpane|test_f2_|test_f3_preview|test_t1_10_session_autosave|test_restore_safety`, with 0 sanitizer lines.
4. `tools/check_function_length.py --base origin/master` reports OK, and every touched function is under 50 lines.
5. Each contract the task touches is cited with the test that proves it.
6. Tests run only through ctest; offscreen only; never touch the user's PrimeEdit dirs or `~/.qttest`; build trees deleted at the end.
7. **No test ever moves anything to a real Trash.** Each Trash test meets the isolation rules in §6: fixtures, `TMPDIR` and cwd inside HOME, with `XDG_DATA_HOME` and the fixture's device checked before acting.
8. Nothing is merged; the PR is the end.

**Release (orchestrator):**
- combined ctest and ASan on the stack tip;
- Umar's output gate on each PR;
- CI green;
- merge in order;
- a release PR for 1.2.1;
- the tag, the `.deb`, the GitHub release, and the checksum check.
