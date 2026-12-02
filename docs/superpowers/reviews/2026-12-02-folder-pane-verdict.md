# Folder pane spec: Umar's verdicts

Spec: `docs/superpowers/specs/2026-12-02-folder-pane.md`

## Round 1 (2026-12-02): **return**

- **Spec reviewed:** 8d8a2c1, sha256 `7ceaac38…78d3`.
- **Tier:** raised to T3 because the draft's Stage 2 moves files to the Trash. He preferred splitting Stage 2 into its own T3 spec and keeping this one at T2 for Stage 1 only, which was adopted.
- **Probes:** run on Qt 6.2.4 and git 2.34.1, offscreen, with a scratch HOME and XDG_DATA_HOME.

**Rubric**

| Item | Result |
|---|---|
| Direction | pass |
| Simplicity | pass |
| Contracts | **blocker** |
| Tests | concern |
| Blast radius | concern |
| Breakdown | concern |
| Tier and header | concern |
| Domain | concern |

**Findings**

| ID | Severity | Finding | How v2 handles it |
|---|---|---|---|
| R1-1 | blocker | Closing pane 2's last tab before opening the next file splits the view apart, because unsplit deletes pane 2 (mainwindow.cpp:1089, 2155). In pane 1 it creates an Untitled tab. If the open fails, the old preview tab is already lost. | Open first, then move the new tab to the old tab's index, then remove the old tab. A failed open leaves the old tab in place. A modified old tab is pinned, never closed. New T3 cases (a)–(c). |
| R1-2 | blocker | The draft's facts are wrong: jsonToWindow runs only when "restore session" is on (mainwindow_remote.cpp:352). The hold is armed only when the file is corrupt. The first write on a healthy launch always happens. Reading isVisible() is unstable. holdProjection needs no change. | Restore follows the preference. The folder is applied synchronously before `setSessionAutosaveEnabled(true)`. `visible` means user intent. C4 is split into C4a (corrupt file held) and C4b (no rewrite once idle). holdProjection is removed from the blast radius. |
| R1-3 | material | The porcelain v1 parser drops C-quoted (non-ASCII) names and renames, and marks ignored folders Modified. Status scans the whole repository. With a symlinked root, the top-level path no longer matches what the model shows. Background status takes index.lock. | Use `-z --no-optional-locks -- .` and map paths through `--show-prefix`. Rename records and a trailing `/` are parsed. Ignored entries do not mark parent folders. New T6 cases. |
| R1-4 | material | The A1 security tests call updateFromRepository synchronously. No asynchronous GitSafe call exists. The draft leaves shutdown and the object's lifetime undefined. | A pure `GitStatusReader::read`, run through QtConcurrent with a QFutureWatcher and a generation counter. The A1 tests call `read()`, and a new test exercises the asynchronous path. Shutdown is stated. |
| R1-5 | material | C5 as written is false for the whole app: the branch label and GitGutter already run git on the UI thread. | C5 is limited to the pane, and the test counts only `status` calls. |
| R1-6 | material | A tab cannot be dragged to the other pane. The real moves (moveToOtherView, unsplit) lose the tab data, and unsplit can leave two preview tabs in one pane. | Both routes pin the tab. Italic comes only from the editor's flag. New T3 cases. |
| R1-7 | material | QTabBar has no per-tab font, so the draft named no way to draw italic and nothing to test. | A paintEvent design, a spike first, the `isTabItalic` test hook, and a preview tab in the screenshots. |
| R1-8 | minor | `activated` fires on a single click under some styles, and a click does not expand a folder by default. | Preview on `clicked`, pin on `doubleClicked` and Return. Folders expand on click. |
| R1-9 | material | No Tasks/DoD section. | §8 added. |
| R1-10 | material | No tier and no fixes_artifact in the header. | T2, with Stage 2 split out. |
| R1-11 | material | The blast radius misses the drop handlers, move and unsplit, the A1 tests, recent files and LSP churn. | All five are listed. Recent files are recorded on pin. Both drop handlers send folders to the root. LSP behaviour is stated. |
| R1-12 | material | Measured: moveToTrash never falls back to a permanent delete. Still open: rename over an existing entry, open tabs after a trash, and the rollback wording. | Moved to the Stage 2 spec. |
| R1-13 | minor | The index is valid at once, so the reveal retry tests nothing. | Expand, select, scrollTo now and again on `directoryLoaded(parent)`. The test checks visualRect and the filtered-out case. |
| R1-14 | minor | A trailing slash on the root is not normalised. | cleanPath at every entry point, plus a T2 case. |
| R1-15 | minor | The draft named the wrong signal. The flag's name clashes with ViewKind::Preview. Binary files do open (read-only). | `modifiedChanged(true)` is the single pin hook. The flag is renamed `isPreviewTab`. The binary case is restated. |
| R1-16 | minor | Docks stack rather than tab. Focus after a preview open is undefined. openContainingFolder takes no path. | Stacking is stated. Focus stays in the tree, and arrow keys open nothing. The path overload goes to the Stage 2 spec. |
| R1-17 | minor | A folder missing at launch is forgotten for good. | The key is kept while the folder is missing. It is dropped only by Close Folder. |

**Open questions**

| Question | Umar's answer | Decision |
|---|---|---|
| Q1 | Follow the "restore session" preference. | Adopted. |
| Q2 | Decide in the Stage 2 spec. | Stage 2 spec. |
| Q3 | Two releases. | Agreed. |

## Round 2, scoped re-check (2026-12-02): **approve**

- **Spec reviewed:** 718ff84, sha256 `527a48fb…11ec1`.
- **Tier:** T2.
- **Scope of the re-check:** only the fixes to round 1's blocker and material findings.

**Round 1 findings:** every blocker and material finding is closed. R1-12 is closed here because it moved to the Stage 2 spec. That spec must:
- refuse a rename onto an existing entry;
- decide Q2;
- correct the rollback wording.

**New minor notes, applied without a re-submit:**

| ID | Note | Fix |
|---|---|---|
| R2-1 | `--no-optional-locks` is a global git option. Placed after `status`, git 2.34 rejects it, so no marker would ever appear. | Moved before `status`. |
| R2-2 | The draft gave the filter-check timeout as 1 s; it is a hard-coded 3 s. A killed process can also wait up to 1 s more. | The real values are stated: about 12 s in the worst case at quit, accepted. |
| R2-3 | The 50 ms timing check would be flaky under ASan. | Gated like the existing timing assertions. |
| R2-4 | The muted-colour fallback for preview tabs is unverified too, because the stylesheet may override it. | The spike checks whichever mechanism is chosen, with a pixel check. If the fallback is chosen, the hook is renamed `isTabPreviewStyled`. |

**Dispatch header:** `spec_verdict: docs/superpowers/specs/2026-12-02-folder-pane.md — Umar round 2, verdict: approve`
