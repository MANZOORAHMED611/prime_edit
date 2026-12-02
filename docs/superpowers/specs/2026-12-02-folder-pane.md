# Folder pane, Stage 1: the pane and preview tabs

**Status:** Approved (Umar round 2, scoped re-check; R2-1 to R2-4 applied as notes)
**Date:** 2026-12-02 · **Base:** `master` at `753afe7` (1.1.7) · **tier: T2.** It adds one key to `session.json` and deletes nothing. The context menu, including Move to Trash, is **Stage 2**. Stage 2 gets its own T3 spec, gated before it is dispatched (§7).
**fixes_artifact:** prime-edit 1.1.7 (`prime-edit_1.1.7_amd64.deb`, tag `v1.1.7` on `753afe7`).
**Release:** 1.2.0.

## 1. Objective

Add a left pane that shows one folder as a tree. Clicking a file opens it, with VS Code behaviour, which Mohammed chose on 2026-11-30:

- A **single click** opens the file in a **preview tab**. The tab title is in italics, and the next single click on another file replaces it.
- A **double-click**, Return, or any change to the file **pins** the tab. It then becomes a normal tab.

This also gives Notepad++ parity: its equivalent feature is "Folder as Workspace".

`FileExplorer` (`src/ui/fileexplorer.{h,cpp}`) and `GitStatusDelegate` already exist, but only tests create them. This work wires them in and fixes their defects (§3.6).

## 2. Scope

**In 1.2.0**
- The dock, View > Folder Pane, File > Open Folder... and File > Close Folder.
- A folder given on the command line, forwarded to a running instance, or dropped onto the window becomes the root.
- Preview tabs.
- Reveal of the active tab's file.
- The `folderPane` session key.
- Git markers, computed off the UI thread with a corrected parser.
- Theme styling.

**Stage 2, with its own spec:** the context menu (New, Rename, Move to Trash, Copy Path, Open Containing Folder, Find in Files here), and the decision about open tabs of files trashed or renamed outside PrimeEdit.

**Backlog:** several root folders at once, a toggle that hides ignored files, drag-and-drop moves inside the tree, remote folders, preview state in the session, and remembering the dock's width.

## 3. Design

### 3.1 Placement and commands
- **The dock:** a `QDockWidget` titled "Folder", with `objectName` `"folderPaneDock"`. It is added with `addDockWidget(Qt::LeftDockWidgetArea, …)` and holds one `FileExplorer`. The MainWindow constructor creates it, hidden. When the Markdown Outline dock is also shown, the two **stack** vertically (Qt's default for `addDockWidget`). They are not tabified.
- **View > Folder Pane:** a checkable action, `m_folderPaneAction`, with no default shortcut. Ctrl+Shift+E belongs to Evaluate Selection (mainwindow.cpp:558), and Notepad++ has no default shortcut for this. The action's checked state is the **user's intent** (§3.5). Checking it with no root set opens the Open Folder dialog; cancelling that dialog unchecks it again. The dock's close button unchecks the action.
- **File > Open Folder...:** placed after Open Recent. It shows `QFileDialog::getExistingDirectory`, starting in the current root, or else in the home folder.
- **File > Close Folder:** enabled only when a root is set. It clears the root and hides the pane. Tabs are not touched.
- **One entry point:** every route goes through `MainWindow::setFolderRoot(const QString &path, bool show)`. It applies `QDir::cleanPath`, keeping the path the user gave: no canonicalisation, so a symlinked path stays as given. The routes are:
  - the dialog;
  - the command line;
  - a forwarded launch;
  - a drop;
  - a session restore.
- **Fixed root:** the root never changes from inside the pane. These are removed:
  - the "Go Up" button;
  - the double-click-a-folder-to-change-root behaviour;
  - the constructor's `setRootPath(QDir::homePath())`.

  A single click on a folder expands it or collapses it. `setExpandsOnDoubleClick(false)` is set, and the click handler calls `setExpanded`.

### 3.2 Folders from the command line, forwarded launches and drops
- **The launch request:** `CommandLine::request` makes every positional argument absolute. `restoreAndOpen` (main.cpp:121) and the single-instance `openRequested` handler split `request.files` with `QFileInfo::isDir()`. The receiver tests this itself:
  - the **last** folder argument goes to `setFolderRoot(path, true)`;
  - the files open as they do today.
- **Ordering:** this happens after `restoreStartupState()`, and therefore after the session's folder, and **synchronously, before `setSessionAutosaveEnabled(true)`** (main.cpp:159). The baseline the hold compares against therefore already contains the final folder (§3.5).
- **The socket protocol is unchanged.** A 1.1.7 instance still running during an upgrade reports "Could not open file" for the folder.
- **Both drop handlers send a dropped folder to `setFolderRoot(path, true)`; files open as before.** The handlers are `Editor::dropEvent` (editor_events.cpp:341-352), which receives most drops, and `MainWindow::dropEvent` (mainwindow.cpp:1254-1264).
- **C1 guard:** `MainWindow::openFileQuietly` refuses a folder with the error "%1 is a folder". No route then passes a folder to `DocumentManager::openDocument`. The routes include recent files, plugins and Go to Definition.

### 3.3 Preview tabs
- **The flag:** `Editor::isPreviewTab()` / `setPreviewTab(bool)`. It lives on the editor, so it survives `removeTab`/`addTab`. Tab data does not survive them. The name avoids `ViewKind::Preview`, which is the large-file view.
- **Italic titles:** `TabBar` draws the title in italics for an editor whose flag is set (§3.3.1). The tooltip appends " (preview)" through `UntrustedText::toolTip`.
- **Target pane:** a preview opens in `activeTabWidget()`, which is the rule File > Open has followed since 1.1.7. There is **at most one preview tab per pane** (C2).

**Single click on a file** (`QTreeView::clicked`, emitted as `FileExplorer::fileActivated(path, Mode::Preview)`):
1. If any pane has the file open, activate that tab. Its preview state does not change.
2. Otherwise, call `openFileQuietly(path, &error, pane)`, with the recent-files policy below. If it fails, show the error through `NotificationBar` (no modal dialog), leave every tab unchanged, and stop.
3. If the pane already had a preview tab P (from before step 2):
   - move the new tab to P's index;
   - then, if P's document reports `isModified()`, pin P and keep it (a defensive branch: C3 makes it unreachable);
   - otherwise close P through `closeTab`. The new tab is already in the pane, so P is never the pane's last tab, and closing it can never unsplit the view or create an Untitled tab.
4. Mark the new tab as preview.
5. Keep keyboard focus in the tree, as VS Code does. Arrow keys move the selection and open nothing.

**Double-click or Return on a file** (`doubleClicked`, plus Return/Enter handled in `keyPressEvent`; `activated` is **not** used, because it fires on a single click under KDE's single-click setting): open the file or activate its tab, pin it, and move focus to the editor. Pinning is idempotent. A double-click also fires `clicked` first; the preview it opens is then pinned. The result is one pinned tab.

**What pins a preview tab.** Pinning is one-way.
- `Document::modifiedChanged(true)` (document.h:182) is the **single** pin hook for edits. That covers typing, Replace in Files on tabs that are not current, and EOL or encoding conversion. A tab is therefore pinned before it can ever hold unsaved work, so no draft can be written for a preview tab (C3).
- A double-click on its tab.
- Save or Save As. These do not change `modified` on a clean document, so they pin explicitly.
- `moveToOtherView` (mainwindow_extended.cpp:622-657), and `unsplit` (mainwindow.cpp:2141-2152). `unsplit` pins every editor it moves, so pane 1 can never end up with two preview tabs.
- Opening the same path through any other route, which goes through `activateOpenEditor`. The routes include File > Open, recent files, the command line, Go to Definition, Find in Files and session restore.

**Recent files.** `DocumentManager::openDocument` calls `addRecentFile` (documentmanager.cpp:56). Preview opens pass a policy that skips that call, and pinning records the file. Clicking through a tree therefore never pushes real entries out of Open Recent.

**Other rules.**
- **LSP and plugins:** a preview open notifies LSP and plugins like any other open (`onEditorOpened`, `broadcastFileOpened`). The per-project LSP consent from 1.1.5 still decides whether a server starts. Replacing a preview tab closes it through `closeTab`, which sends `didClose`. No new LSP behaviour is added. The cost is that clicking through files of a consented language reuses one server; it does not start one per file.
- **Binary files** open read-only with the lossy-decoding notice (mainwindow_extended.cpp:404-414), as in 1.1.7. Only an open that genuinely fails goes to the notification bar.
- **Large files** use the large-file view with the wait cursor, as today.
- **Rapid clicks:** a click that arrives while an open is running is coalesced. Only the most recent click that is still pending runs when the open returns.
- **Sessions:** a preview tab is saved and restored like any tab, and it comes back pinned.

#### 3.3.1 Drawing the italic title (spike first)
`QTabBar` has no font setting per tab, and `TabBar` is styled through a stylesheet (tabwidget.cpp:239-256).

**Design.** `TabBar::paintEvent` draws each tab through `initStyleOption(&opt, i)` and `QStylePainter::drawControl(QStyle::CE_TabBarTab, opt)`, setting the painter font to italic for preview editors. It also:
- handles the tab being dragged;
- is matched in `tabSizeHint`, which measures with the same font;
- draws the existing close buttons and the language badge unchanged.

**Spike.** Task F3 starts with a throwaway spike that checks `QStyleSheetStyle` honours the painter font. If it does not, the fallback keeps the stylesheet and gives the preview tab a muted text colour (`setTabTextColor`), plus the tooltip. The stylesheet's `color` on `QTabBar::tab` may override that too, so the spike verifies **whichever mechanism is chosen** with a `grab()` pixel check (R2-4). If the fallback is chosen, the test hook is renamed `isTabPreviewStyled`. The spike result and the chosen mechanism are reported before F3 continues.

**Test hook:** `TabBar::isTabItalic(int)` comes from the editor flag. Both themes' `grab()` screenshots include a preview tab.

### 3.4 Reveal the active tab's file
When the current tab changes, or a file is saved under a new path, and the file lies under the root (a `cleanPath` prefix test on whole path components):
1. expand the folders above it;
2. select it with `setCurrentIndex`, which opens nothing (C7);
3. call `scrollTo(EnsureVisible)` at once;
4. call `scrollTo` once more on `directoryLoaded(parent)`, because the parent's listing may be inserted and sorted later.

A file outside the root, or one hidden by the filter box, changes nothing. A programmatic selection emits neither `clicked` nor `doubleClicked`; Umar measured this on 6.2.4.

### 3.5 The `folderPane` session key
- **The key:** `Session::windowToJson` writes
  ```json
  "folderPane": { "root": "/abs/clean/path", "visible": true }
  ```
  The key is written whenever `MainWindow::folderRoot()` is set, and omitted when no root is set.
- **What `visible` means:** `m_folderPaneAction->isChecked()`, the user's intent. It is never `QDockWidget::isVisible()`, which is false before `show()` and for a dock that is covered.
- **Restore** happens in `jsonToWindow`. It therefore follows the "restore session" preference, as geometry and files already do (mainwindow_remote.cpp:352-353). That was Umar's answer to Q1, and it is adopted.
  - A `root` that is not a string, or not absolute after `cleanPath`, is ignored.
  - **A folder that is missing at restore is kept**, so an external drive that is not mounted yet does not forget the workspace. `folderRoot()` stays set and the pane stays hidden, so the key is written back unchanged. Only Close Folder, or a new root, replaces it. Opening the pane afterwards shows "Folder not found: <path>" in the pane, set through `UntrustedText::plainLabel`. The check is a single `QFileInfo::isDir` stat, the same cost as restoring a file tab. A stale network mount can block it, as it can block the file tabs; that is accepted.
- **Named sessions** use the same functions, so they carry the folder too. Loading one that has no `folderPane` key leaves the current folder as it is.
- **The hold, as it really works** (Umar R1-2):
  - The hold is armed only when `session.json` is corrupt, and then `jsonToWindow` never runs.
  - `rebaseHold` takes the baseline inside `setSessionAutosaveEnabled(true)`.
  - Because §3.2 applies every folder synchronously before that call, a launch with a corrupt file and `prime-edit <dir>` keeps the corrupt file (C4a).
  - `holdProjection` is unchanged: it already keeps every key except geometry.
  - On a healthy profile the first write after launch always happens (`m_lastWritten` starts empty). Later idle ticks must not rewrite the file (C4b).
- **Compatibility:** 1.1.7 ignores the key and drops it on its next save, so a downgrade forgets only the folder. The format version is unchanged.

### 3.6 Fixes to the existing widget and the git markers
- **Reader:** `GitStatusReader::read(const QString &root) -> QHash<QString, GitStatus>`, in `src/core/gitstatusreader.{h,cpp}`. It is pure and synchronous. It is not a QObject and holds no UI types, so it is safe off the UI thread: `GitSafe::run` uses a local `QProcess` and shares no state (gitsafe.cpp:81-86). It runs, in the root:
  1. `rev-parse --show-prefix`. A non-zero exit means "not a repository", and the result is empty.
  2. The existing `GitSafe::filterOverrides` check. If overriding is not possible, the result is empty.
  3. `git <filter -c overrides> --no-optional-locks status --porcelain=v1 -z --ignored --ignore-submodules=all -- .`. `--no-optional-locks` is a **global** option and goes before `status`; after it, git 2.34 rejects it (R2-1). It means a background status never takes `index.lock`, so it cannot block a commit.
- **Parsing.** Records are split on NUL.
  - A rename or copy record (`R`/`C`) takes the next field as its source, which is skipped.
  - A trailing `/` is stripped.
  - The prefix from step 1 is removed from each path, which is then joined to the **root as displayed**. Paths are never joined to the top level, which differs when the root is reached through a symlink.
  - Modified, Added, Deleted, Renamed, Conflicted and Untracked entries mark their parent folders inside the root as Modified, as today.
  - **Ignored entries never mark parents.**
  - An untracked or ignored folder entry marks that folder itself.
- **Asynchronous use.** `GitStatusDelegate::updateFromRepository` becomes:
  - `QtConcurrent::run([root, generation] { return GitStatusReader::read(root); })`;
  - a `QFutureWatcher` owned by the `FileExplorer`;
  - on finish, on the UI thread: if `generation` still matches, apply the result and repaint the viewport; otherwise drop it.

  The lambda captures values only and never touches `this`, the delegate or the model.
- **Shutdown and lifetime.**
  - Destroying the `FileExplorer` deletes the watcher, so a late result is never delivered.
  - The running read is not cancelled. `QApplication`'s destructor waits for the global pool, which can mean the git timeouts.
  - Those timeouts are today's values, unchanged: 1 s for `rev-parse`, 3 s for the filter check (hard-coded in `GitSafe::filterOverrides`, gitsafe.cpp:100) and 5 s for status. Each timed-out process can wait up to 1 s more after it is killed (gitsafe.cpp:38). The worst case at quit is therefore about 12 s, and only with a repository that hangs git. This is accepted; there is no timeout parameter (R2-2).
- **Refresh:** when the root is set, when a file under the root is saved (500 ms debounce), and on the Refresh button. There is no polling. No root means no git process (C5).
- **Styling:** the hard-coded `#2d2d2d`/`#ccc` label is replaced by the current theme's palette, and the pane re-applies on `ThemeManager::themesChanged` and on a theme switch. The emoji buttons are replaced by the toolbar's icon set, leaving Open Folder, Refresh and Collapse All.
- **Untrusted text:** names are painted by the model and the delegate as plain text. Every label and tooltip that shows a path uses `UntrustedText`.

## 4. Contracts

- **C1.** No path that is a folder reaches `DocumentManager::openDocument`.
- **C2.** At any time, each pane holds at most one preview tab. This holds across `moveToOtherView` and `unsplit`.
- **C3.** A preview tab never has unsaved changes. `modifiedChanged(true)` pins it first, so no draft belongs to a preview tab.
- **C4a.** With a corrupt `session.json` and a real startup with `prime-edit <dir>`, the corrupt bytes survive N idle ticks.
- **C4b.** On a healthy profile with `folderPane` set, after the first write following launch, N idle ticks leave the file's inode and mtime unchanged. This holds with the window not yet shown, and with the dock stacked with the Outline dock.
- **C5.** `FileExplorer` and `GitStatusDelegate` start no git process on the UI thread, and none while no root is set. This is about the folder pane only: the branch label and GitGutter are out of scope.
- **C7.** Revealing a file never opens or activates a tab, and never changes the tab count.
- **C8.** A single click in the tree never shows a save prompt and never closes a modified tab. If a preview open fails, the existing preview tab is left where it was.

## 5. Test strategy

Every test is written failing first and run through ctest, offscreen.

- **T1** (`test_f1_folderpane`), folders vs files:
  - `openFileQuietly(dir)` returns null with "is a folder", and `DocumentManager` is never called (C1);
  - a folder dropped onto the editor, and one dropped onto the window, sets the root and opens no tab, with no modal dialog.
- **T2** (`test_f1_folderpane`), the command line:
  - `a.txt dirA dirB` gives root dirB, opens a.txt, and adds no error tab;
  - `dir/` gives root `dir` (cleanPath);
  - a forwarded request behaves the same, through the existing in-process forward harness.
- **T3** (`test_f3_preview`), preview rules:
  - click A, then click B: one tab, B, at A's index, `isTabItalic` true;
  - double-click: pinned, and focus is in the editor;
  - a single click keeps focus in the tree;
  - clicking an open file activates it;
  - File > Open of the preview tab's path pins it;
  - Save pins, and so does a modification not made by typing (EOL conversion);
  - typing pins, and the next click opens a second tab;
  - **(a)** split view with pane 2 holding only a preview tab, then click another file: pane 2 still exists and holds exactly one preview tab, the new file;
  - **(b)** pane 1 holding only a preview tab, then click: no Untitled tab appears;
  - **(c)** the new file fails to open: the old preview tab is unchanged, at the same index, and the notification bar shows the error (C8);
  - unsplit with a preview tab in each pane leaves at most one preview tab (C2);
  - Move to Other View pins;
  - a preview open adds nothing to Open Recent, and pinning adds the file;
  - five rapid clicks leave one preview tab, showing the last file.
- **T4** (`test_f3_preview`), reveal:
  - a file several folders deep becomes current, and its row's `visualRect` lies inside the viewport once loading ends;
  - the tab count is unchanged (C7);
  - a file outside the root, or one hidden by the filter, changes nothing.
- **T5** (`test_f2_session_folder`, plus an extension of `test_t1_10_session_autosave`):
  - the key round-trips, with both `visible` values;
  - a missing folder keeps the key and leaves the pane hidden;
  - a root that is not a string, or is relative, is ignored;
  - a 1.1.7 `session.json` without the key loads unchanged;
  - **C4a:** extend `corruptHoldSurvivesRealStartup` with a folder argument;
  - **C4b:** modelled on `unchangedStateDoesNotRewrite`, covering a window not yet shown and the dock stacked with the Outline dock;
  - with "restore session" off, the key is not applied.
- **T6** (`test_f2_gitstatus`, calling `GitStatusReader::read` directly), markers in a scratch repository:
  - a root that is a subfolder of the repository;
  - a modified `café.txt`;
  - a renamed-then-modified file;
  - an ignored `build/`, whose parent is not marked;
  - an untracked folder;
  - a root reached through a symlink.

  **Asynchronous path:** with a PATH shim git that sleeps 3 s on `status`, `setRootPath` returns within 50 ms (a timing assertion, gated like the existing ones in CMakeLists.txt:254-261 so it runs only in Release builds without sanitizers; the rest of the test also runs under ASan, R2-3); a stale result for an old root is dropped; and a standalone `FileExplorer` with no root starts no `status` (the shim counts only `status` calls) (C5).
- **A1 security suites:** `test_a1_git_gutter` (lines 87-90) and `test_a1_git_vectors` (lines 62-65) switch to calling `GitStatusReader::read` directly. A new EvilRepo case waits on the asynchronous path and checks both that status ran and that no repository program ran.
- **For the whole release:**
  - the full ctest suite passes;
  - the touched suites pass under ASan with zero sanitizer lines;
  - offscreen `grab()` screenshots of the pane with a preview tab, in the light and dark themes.

## 6. Blast radius and rollback

**New**
- `src/core/gitstatusreader.{h,cpp}`
- `Editor::isPreviewTab`
- `TabBar` paint and `isTabItalic`
- `MainWindow::setFolderRoot`/`folderRoot`, the dock and its actions
- the `folderPane` key

**Changed**
- `FileExplorer`, `GitStatusDelegate`
- `openFileQuietly` (refuses folders, and takes the recent-files policy)
- `DocumentManager::openDocument` (the recent-files policy)
- `restoreAndOpen` and the forwarded-request handler
- `Editor::dropEvent`, `MainWindow::dropEvent`
- `moveToOtherView`, `unsplit` (pin)
- `windowToJson`, `jsonToWindow`
- `test_a1_git_gutter`, `test_a1_git_vectors`, `test_t1_10_session_autosave`
- `html-docs/guide.html`

**Not touched:** drafts and their format, remote files, how LSP starts and its consent, plugins (preview opens broadcast like any open), and `holdProjection`.

**Rollback:** revert the merge and ship the previous version. 1.1.7 ignores the `folderPane` key and drops it on its next save. Nothing else is stored, and drafts are untouched.

## 7. Open questions

- **Q1:** settled. Restore follows the "restore session" preference (§3.5).
- **Q2:** the open tabs of files that are trashed or renamed. This goes to the **Stage 2 spec**, which must settle it before dispatch. Umar's recommended default is the VS Code behaviour: the tab stays open with its text and is marked deleted, a modified tab keeps its draft, and nothing closes without the user choosing it.
- **Q3:** settled. 1.2.0 ships this spec; 1.2.1 ships Stage 2 after its own T3 gate.

## 8. Tasks and definition of done

**Branches** are stacked on `master` 753afe7. Every brief carries `spec_verdict: docs/superpowers/specs/2026-12-02-folder-pane.md — Umar round N, verdict: approve`.

| Task | Owner | Branch | Content | Depends on |
|---|---|---|---|---|
| F1 | Ali (UI) | `feat/f1-folder-dock` | §3.1, §3.2: the dock, actions, `setFolderRoot`, FileExplorer fixes (fixed root, click to expand, buttons, theme, no initial root), C1 guard, drop handlers, command-line and forwarded split. Tests T1, T2. | none |
| F2 | Uthman (data) | `feat/f2-folder-data` | §3.5, §3.6: the session key and its restore; `GitStatusReader`, the asynchronous delegate, the A1 test changes; the recent-files policy in `DocumentManager::openDocument`. Tests T5, T6. | F1 (`setFolderRoot`/`folderRoot` and the action) |
| F3 | Ali (UI) | `feat/f3-preview-tabs` | §3.3, §3.4: the spike first (§3.3.1), the preview flag, the pin hooks, the replacement order, recent files recorded on pin, moveToOtherView and unsplit, reveal, focus. Tests T3, T4. Guide page section. | F2 (the recent-files policy) |

**DoD for every task**
1. Each new test fails first, on the branch's base, and the PR description shows that output.
2. `ctest --output-on-failure` on a Release build passes in full.
3. An ASan build (`-DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer"`) passes `ctest -R` over the task's suites, plus `test_a1_git|test_t1_10_session_autosave|test_restore_safety|test_e3_window`, with zero sanitizer lines.
4. `python3 tools/check_function_length.py` passes on the changed files, with no new violations.
5. The receipt cites every contract C1–C8 the task touches, with the test that proves it.
6. Tests run **only through ctest**; no test binary is ever executed directly. Offscreen only. Never touch `~/.config/PrimeEdit`, `~/.local/share/PrimeEdit` or `~/.qttest`. Build trees are deleted at the end.
7. Nothing is merged. A pushed branch and a PR are the end of the task.

**F3 also:** add a "Folder pane" section to `html-docs/guide.html` and take the two theme screenshots.

**Release (orchestrator):**
- combined ctest and ASan on the stack tip;
- Umar's output gate on each PR;
- CI green;
- merge in order;
- a release PR for 1.2.0;
- tag, `.deb`, GitHub release and checksum check.
