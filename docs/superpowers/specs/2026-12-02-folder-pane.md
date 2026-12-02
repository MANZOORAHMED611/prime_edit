# Folder pane (VS Code-style, with preview tabs)

- **Date:** 2026-12-02
- **Status:** Draft, awaiting Umar's spec gate
- **Base:** master 753afe7 (v1.1.7)
- **Why this is high-risk:** it adds a field to `session.json` (stored data), and Stage 2 deletes files (to the Trash). Both are on the high-risk list.

## 1. Objective

Add a left pane that shows one folder as a tree. Clicking a file opens it, with VS Code behaviour, which Mohammed chose on 2026-11-30:

- A **single click** opens the file in a **preview tab**. The tab title is in italics, and the next single click on another file replaces it.
- A **double-click**, or editing the file, **pins** the tab. It then becomes a normal tab.

This also gives Notepad++ parity: its equivalent feature is "Folder as Workspace".

PrimeEdit already has a `FileExplorer` widget (`src/ui/fileexplorer.{h,cpp}`, 196 lines) and a `GitStatusDelegate`, but nothing creates either one. This work turns them into the folder pane and fixes the defects listed in §3.6.

## 2. Scope

The work ships as two stages, each its own batch and release.

**Stage 1 (release 1.2.0)**
- A dock on the left, plus View > Folder Pane, File > Open Folder... and File > Close Folder.
- `prime-edit <dir>` sets the folder; it works in a fresh launch and when forwarded to a running instance.
- Single click opens a preview tab, double-click opens a pinned tab, and the preview tab follows the rules in §3.3.
- The pane follows the active tab: it reveals the tab's file in the tree.
- The folder and the pane's visibility are remembered in `session.json`.
- Git status markers, computed off the UI thread.
- Styling comes from the current theme, replacing the hard-coded colours.

**Stage 2 (release 1.2.1)**
- A context menu with: New File, New Folder, Rename, Move to Trash, Copy Path, Copy Relative Path, Open Containing Folder, and Find in Files in this folder.

**Out of scope, sent to the backlog**
- Several root folders at once.
- A toggle that hides ignored files.
- Moving files by drag-and-drop inside the tree.
- Remote (ssh) folders.
- Showing preview state in the session. Preview tabs are restored as normal tabs.

## 3. Design

### 3.1 Placement and commands
- **The dock:** a `QDockWidget` titled "Folder", `objectName` `"folderPaneDock"`, placed in `Qt::LeftDockWidgetArea`. It holds a `FileExplorer`, is created once in the MainWindow constructor, and is hidden until a folder is set. The Markdown Outline dock is also on the left; Qt tabs the two together when both are shown, and that is accepted.
- **View > Folder Pane:** a checkable action that follows the dock's visibility. It has no default shortcut: Ctrl+Shift+E is taken by Evaluate Selection, and Notepad++ has no default shortcut for this either.
- **File > Open Folder...:** placed after Open Recent. It shows `QFileDialog::getExistingDirectory`, starting in the current folder or else the home folder. A chosen folder becomes the root and the pane is shown.
- **File > Close Folder:** enabled only when a folder is set. It clears the root and hides the pane. Open tabs are not touched.
- **Fixed root:** the root does not change from inside the pane. The existing "Go Up" button and the double-click-a-folder-to-change-root behaviour are removed. A click on a folder expands or collapses it, as in VS Code.

### 3.2 Command line and forwarded launches
- **The launch request:** `CommandLine::request` already makes every positional argument absolute. `restoreAndOpen` (main.cpp) and the single-instance `openRequested` handler split `request.files` into folders and files:
  - The **last** folder argument becomes the root, and the pane is shown.
  - The files open as they do today.
- **Restore order:** a folder given on the command line replaces the folder restored from the session. It is applied after `restoreStartupState()`.
- **The socket protocol is unchanged,** because a folder is just another absolute path.
  - If a 1.1.7 instance is still running during an upgrade, it reports "Could not open file" for the folder.
  - The receiver tests `QFileInfo::isDir()` itself and does not trust any flag from the sender.
- **Folders never reach `openFile`:** `MainWindow::openFileQuietly` refuses a folder with the error "%1 is a folder", so no other route (recent files, drag-and-drop, plugins) passes a folder to `DocumentManager`. Dropping a folder onto the window sets the root instead.

### 3.3 Preview tabs
- **The flag:** preview state is stored on the editor as `Editor::isPreview()` / `setPreview(bool)`, so it travels with the widget when a tab is moved between panes.
  - When the flag is set, the tab title font is italic. `TabBar` applies this per tab, from a tab-data role or the editor flag; it does not use a global stylesheet.
  - The tooltip gets " (preview)" through `UntrustedText::toolTip`.
- **At most one preview tab per pane,** in the pane the open goes to. That is `activeTabWidget()`, the same rule as File > Open since 1.1.7.

**Single click on a file in the tree** (`FileExplorer::fileActivated(path, Preview)`):
1. If any pane already has the file open, activate that tab. Its preview state does not change.
2. Otherwise, if the target pane has a preview tab, close it and open the new file **at the same index** as a preview tab.
   - Because of the pinning rules below, the preview tab can never have unsaved changes when it is closed here. Even so, the close goes through the normal `closeTab` path, so a modified tab would still ask.
3. Otherwise, open the file as a new preview tab in the target pane.

**Double-click, or Enter, on a file** (`fileActivated(path, Pinned)`): open the file or activate its tab, and pin it.

**Pinning:** a preview tab is pinned by any of these:
- the document's first modification, through `modificationChanged(true)` or the first undoable edit;
- a double-click on its tab;
- Save or Save As;
- dragging it to the other pane;
- opening the same path through any route other than a single click in the tree (File > Open, recent files, command line, Go to Definition, Find in Files, and so on).

Pinning is one-way.

**Other rules:**
- **Files that fail to open:** this covers binary, unreadable and very large files. The failure is reported in the notification bar (`NotificationBar`), not in a modal box, so arrowing through the tree is not interrupted. A file that needs the large-file view opens as it does today, with the wait cursor. While one open is in progress, a second single click is queued, not run inside it, so a quick series of clicks keeps only the last.
- **The untitled tab:** the existing rule that the first opened file replaces the untouched "Untitled 1" tab applies to preview opens too.
- **Sessions and drafts:** a preview tab is saved and restored like any other tab, as a pinned tab, so no session field records preview state. Drafts never belong to a preview tab, because editing pins it first.

### 3.4 Follow the active tab
- **Revealing the file:** when the current tab changes, or a file is saved under a new path, and the file is inside the root, the tree:
  - expands the folders above it;
  - selects the file;
  - scrolls it into view (`QTreeView::scrollTo`, `EnsureVisible`).
- **No feedback loop:** this selection change must never open anything. The pane opens files only from `clicked`, `doubleClicked` and `activated`, and a programmatic selection emits none of them. Tests check this.
- **Files outside the root:** nothing happens, and the root does not change.
- `QFileSystemModel` loads folders asynchronously, so the reveal retries on `directoryLoaded` until the file's index exists. It gives up after the folders on the path have loaded.

### 3.5 Session field and the hold
- **The new field:** `Session::windowToJson` writes one new top-level key:
  ```json
  "folderPane": { "root": "/abs/path", "visible": true }
  ```
  - The key is omitted when no folder is set.
  - Named sessions use the same `windowToJson` and `jsonToWindow`, so they carry the folder too. Loading a named session that has no `folderPane` key leaves the current folder unchanged.
- **Restore:** `jsonToWindow` restores the key on every launch, like the window geometry, whether or not the "restore files" preference is on. Remembering a folder opens no documents.
  - If the folder no longer exists, or is not a folder, the key is dropped, the pane stays hidden, and nothing is reported.
  - A `root` that is not a string, or is not absolute, is ignored.
- **The hold:** `holdProjection` keeps the `folderPane` key. Restoring it writes back the same value, so the startup hold is not released early. The C4 test below checks that the session file is not rewritten.
- **Compatibility:**
  - 1.1.7 and older ignore the unknown key, which is how `QJsonObject` behaves, and remove it on their next save. A downgrade therefore forgets the folder and loses nothing else.
  - No format version changes.
- **Dock geometry:** the dock's width uses Qt's default. No `saveState` is added, because none of the existing docks use it. Remembering the width goes to the backlog.

### 3.6 Fixes to the existing widget
- **Git status off the UI thread:** `GitStatusDelegate::updateFromRepository` currently runs `git status` synchronously, with up to 1 s + 5 s of timeouts, inside `setRootPath`. On a large repository that freezes the window.
  - Move it to a worker: `QtConcurrent::run`, or an asynchronous `GitSafe` call if one exists. The result is applied on the UI thread.
  - A result for a root that is no longer current is discarded, using a generation counter.
  - The GitSafe hardening stays: no hooks, fsmonitor or repository filters, and no recursion into submodules.
- **Paths are relative to the repository top level:** porcelain paths are relative to the top level, not to the folder shown. The worker runs `rev-parse --show-toplevel` once and joins each path to the top level. Markers must be correct when the root is a subfolder of a repository.
- **When markers refresh:** when the root is set, when a file inside the root is saved (with a 500 ms debounce), and on the Refresh button. There is no polling.
- **Styling:** the hard-coded `#2d2d2d` / `#ccc` path label is replaced by the theme's palette. The pane re-applies its colours on `ThemeManager::themesChanged` and on a theme switch.
- **Buttons:** the emoji tool buttons (📁 ⬆ 🔄) are replaced by the icon set the toolbar uses. "Go Up" is removed (§3.1). The remaining buttons are Open Folder, Refresh and Collapse All.
- **The initial root:** the constructor's `setRootPath(QDir::homePath())` is removed. The pane has no root until one is set, so no git process starts at launch.
- **Untrusted names:** file names are painted as plain text by the model and delegate. Any tooltip or label that shows a name or path uses `UntrustedText` (1.1.7 E1).

### 3.7 Stage 2: context menu

| Item | Behaviour |
|---|---|
| New File / New Folder | An inline name editor in the tree. The name is refused if it is empty, contains `/`, or already exists. A new file opens pinned. |
| Rename | Inline editing, with `QFile::rename` / `QDir::rename`. An open document under the old path is retargeted to the new path, keeping its undo history and modified state. Retargeting goes through a new `Document::adoptMovedPath(newPath)`, which reuses the bookkeeping Save As does: the watcher, `filePathChanged`, the tab title, recent-files, and LSP close and reopen. When a folder is renamed, every open document under it is retargeted. |
| Move to Trash | Confirmation dialog: "Move '<name>' to the Trash?", with the name in plain text. If the item is a folder, the dialog adds the number of files in it. The move uses `QFile::moveToTrash`. **If it fails, nothing is deleted:** the error is reported and there is no fallback to a permanent delete. Open tabs for trashed files stay open and are handled as files deleted outside the editor (see Open question 2). |
| Copy Path / Copy Relative Path | Copies to the clipboard. Relative paths are relative to the root. |
| Open Containing Folder | Reuses `MainWindow::openContainingFolder` with that path. |
| Find in Files... | Opens Find in Files with its folder field set to that folder, or to the file's parent folder. |

All file operations act only on paths inside the root, checked with the canonical-path prefix test. A symlink inside the root that points outside it can be opened, but Rename and Trash act on the link itself, never on its target.

## 4. Contracts

- **C1.** No code path passes a folder to `DocumentManager::openDocument`.
- **C2.** At any time, each pane has at most one preview tab.
- **C3.** A preview tab never has unsaved changes. The first edit pins it before a draft can be written.
- **C4.** Restoring the same `folderPane` value never rewrites `session.json` by itself. The hold stays held.
- **C5.** No git process runs on the UI thread, and no git process runs at all while no folder is set.
- **C6.** Stage 2: no operation deletes anything permanently. Move to Trash either moves the item to the Trash or changes nothing.
- **C7.** Revealing a file in the tree never opens or activates a tab.

## 5. Test strategy

All tests are regression tests run through ctest, with `QT_QPA_PLATFORM=offscreen`. Each test is written failing first, against 1.1.7 behaviour where that applies.

**Stage 1**
- **T1, folders vs files:** `openFileQuietly(dir)` returns null with the "is a folder" error. `DocumentManager` gets no call (C1).
- **T2, command-line split:** `prime-edit a.txt dirA dirB` gives root dirB, opens a.txt, and leaves no error tab. A forwarded request does the same, using the existing in-process forward test harness.
- **T3, preview rules:** the steps of §3.3:
  - click file A, then click file B: one tab, B, at the same index, italic;
  - double-click: pinned;
  - typing a character pins the tab, and the next click opens a second tab;
  - clicking a file that is already open activates its tab;
  - File > Open of the preview tab's path pins it;
  - Save pins;
  - with a split view, each pane has at most one preview tab (C2);
  - moving a preview tab to the other pane pins it.
- **T4, reveal:** a file deep in the tree that is not yet loaded gets selected after `directoryLoaded`. The tab count is unchanged (C7). A file outside the root changes nothing.
- **T5, session:**
  - save then restore round-trips root and visible;
  - a missing folder drops the key;
  - a non-string or relative root is ignored;
  - the session file stays unchanged after a restore and idle (C4, compared by mtime and bytes);
  - a 1.1.7-format `session.json` without the key loads unchanged.
- **T6, git markers:**
  - with the root a subfolder of a repository, a modified file there gets the modified marker;
  - `setRootPath` returns within 50 ms while a fake slow `git` (a PATH shim sleeping 3 s) runs (C5);
  - a stale result for an old root is discarded;
  - no git process starts while no folder is set.
- **T7, opening failures:** a binary or unreadable file opened by single click produces a notification and no modal dialog. Five rapid single clicks leave one preview tab, showing the last file.

**Stage 2**
- **T8:** rename of an open, modified file keeps its undo history, its modified state and its tab. Rename of a folder retargets the open files in it.
- **T9:** Move to Trash with `XDG_DATA_HOME` inside the test HOME moves the file to that Trash. When the Trash folder is made unwritable (or the move is forced to fail), the file is still there and an error is shown (C6). Nothing outside the root is acted on, and symlinks are trashed, not their targets.
- **T10:** New File refuses a name that is empty, contains a slash, or already exists.

**For both stages**
- An ASan build of the touched suites runs with zero sanitizer lines.
- The full ctest suite passes.
- Before release, an offscreen screenshot of the pane in the light and dark themes is captured with `grab()`.

## 6. Blast radius

- **New:** the folder dock, the preview flag on `Editor`, per-tab italic in `TabBar`, the `folderPane` session key, and the asynchronous git status worker.
- **Changed:**
  - `openFileQuietly` (refuses folders);
  - `restoreAndOpen` and the forwarded-request handler (folder split);
  - `windowToJson`, `jsonToWindow` and `holdProjection`;
  - `FileExplorer` and `GitStatusDelegate`.
- **Stage 2 adds:** `Document::adoptMovedPath`, and the file operations.
- **Not touched:** drafts, the draft format, remote files, LSP startup, and plugins (`broadcastFileOpened` fires for preview opens, as for any open).
- **Risks:**
  - *Preview replacement closing a tab that holds work:* C3 and T3 cover it, and the close still goes through `closeTab`, which asks.
  - *Session rewrites at launch:* C4 and T5 cover them.
  - *Trash failures:* C6 and T9 cover them.

## 7. Rollback

- **Stage 1:** revert the merge and release the previous version. The `folderPane` key is ignored by older versions and dropped on their next save, so no migration and no clean-up are needed. Drafts are untouched.
- **Stage 2:** revert the merge. Files moved to the Trash can be restored from it, through the file manager or `~/.local/share/Trash`.

## 8. Open questions (for Umar; the defaults are taken unless changed)

1. **Restore the folder even with "restore files" off?** Default: yes, like the window geometry, because it opens no documents.
2. **A file trashed or renamed outside PrimeEdit while it is open:** the DocumentManager watcher already sees it. The current behaviour (§3.7, Move to Trash) is confirmed with a probe during Stage 2; if it is not acceptable, the fix gets its own finding. It is not part of this spec.
3. **Releases:** 1.2.0 for Stage 1 and 1.2.1 for Stage 2. The alternative is one 1.2.0 with both stages, which saves a release cycle but delays the first look. Default: two releases.
