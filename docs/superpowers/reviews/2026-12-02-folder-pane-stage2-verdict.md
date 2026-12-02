# Folder pane Stage 2 spec: Umar's verdicts

Spec: `docs/superpowers/specs/2026-12-02-folder-pane-stage2.md`

## Round 1 (2026-12-02): **return**

- **Reviewed:** 3b980b8, sha256 `6ddbe947…c90f`.
- **Tier:** T3, confirmed.
- **Probes:** kernel 7.2.15, glibc 2.35, Qt 6.2.4, offscreen, with a scratch HOME and XDG_DATA_HOME. The real Trash was not touched.

**Rubric**

| Item | Result |
|---|---|
| Direction | concern |
| Simplicity | pass |
| Contracts | **blocker** |
| Tests | concern |
| Blast radius | concern |
| Breakdown | pass |
| Tier and header | pass |
| Domain | pass |

**Measured**
- `renameat2` with RENAME_NOREPLACE returns EEXIST on ext4 and tmpfs, including onto a dangling symlink, and it renames a symlink as the link itself.
- `O_EXCL` and `mkdir` return EEXIST onto a dangling symlink.
- **`QFile::moveToTrash` returns true when the Trash cannot be set up.** It moves the item to `<cwd>/files/` and writes `<cwd>/info/`. errno after the call is unreliable.
- QFileSystemWatcher emits nothing when a watched file's parent folder is renamed.
- An F2 tree action is ambiguous with the window-level Rename Symbol F2, so neither fires.

**Findings**

| ID | Severity | Finding | How v2 handles it |
|---|---|---|---|
| R1-1 | blocker | `moveToTrash`'s silent cwd fallback breaks the restorable-Trash promise. Errors cannot be classified from errno. | Resolve the freedesktop Trash first and refuse if it is unusable. Postcondition: the item must land in `<trash>/files/`; otherwise move it back and fail. Errors are classified by FileOps' own checks. T1 rewritten. |
| R1-2 | material | Documents opened through another path spelling (a symlink, Open Recent) are missed by the string-prefix match. | Collect affected documents by identity (dev and inode, or canonical path) before the call. T3 and T4 cases through a symlinked folder. |
| R1-3 | material | A parent folder renamed or trashed outside PrimeEdit is never detected. | Stat open documents when the window regains focus and on tab activation, feeding the same 250 ms recheck and `fileMissing` flow. T5 case. |
| R1-4 | material | `markMissingOnDisk` on partial views and read-only documents would cache huge drafts and give a wrong prompt. | Keep never flags those. The bar suggests Save As where it is allowed. T5 cases. |
| R1-5 | material | After a folder trash, Save cannot write back, and a stale watch is left. | The watch is removed explicitly when a file goes missing, and a save re-adds it. The notice for a document whose folder was trashed says to use Save As. T4 cases. |
| R1-6 | material | F2 is ambiguous with Rename Symbol. | Handled through the tree's event filter (ShortcutOverride). T2 covers F2 in the tree and in the editor. |
| R1-7 | material | Two triggers are named for the UI update. Path-keyed state is missing (`m_ownSaves`, `m_pendingReloads`, the reload bar). LSP would be reopened twice. | One trigger, `fileOperationDone`. Every path-keyed state is listed and moved. LSP reopens once. T3 cases. |
| R1-8 | material | Trash tests can reach a real `/tmp/.Trash-$uid` or the cwd. | Fixtures, TMPDIR and cwd all inside the test HOME. Each Trash test asserts XDG_DATA_HOME is under HOME and the fixture is on HOME's device. |
| R1-9 | minor | The immediate save needs a named call. | `if (sessionAutosaveActive()) { Session::instance().save(this); backupDrafts(); }` |
| R1-10 | minor | A document can show in both panes. | Every view is handled, iterating over a `QPointer` snapshot. T4 case. |
| R1-11 | minor | The C1 grep list is incomplete. | Extended list, with comments stripped first. |
| R1-12 | minor | The folder count skips dot files, and a symlink to a folder would be counted through. | The Hidden and System filters are added. A link gets its own message with no count. |
| R1-13 | minor | Three edges were missing: an empty canonical path, a new name the tree hides, and Keep adding to Open Recent. | An empty canonical path is refused. A hidden name gets a status note. Keep never adds to Open Recent. |

**Open questions**

| Question | Answer |
|---|---|
| Q1 | Agreed: a trash closes an unmodified tab, as Notepad++ does. Safe only once R1-1 is fixed. |
| Q2 | Agreed: re-detect the language only when the extension changes, with a single LSP reopen. |
| Q3 | Agreed: "Move to Trash" is the default button, on the same condition as Q1. |

**Round 2 scope:** only the fixes to R1-1 through R1-8.

## Round 2, scoped re-check (2026-12-02): **approve**

- **Reviewed:** 9eca8d2, sha256 `d2dc6476…57e2`.
- **Tier:** T3.
- **Round 1:** R1-1 through R1-8 are closed.
- **Measured:** the event filter's ShortcutOverride fix for F2 and Delete works with the window-level Rename Symbol shortcut present.

**New minor notes, applied without a re-submit:**

| ID | Note | Fix |
|---|---|---|
| R2-1 | The `documentsUnder` rule needed spelling out. | Take the item with `lstat`; match when `lstat` or `stat` of any prefix of the document's own path equals it; T1 rewritten as two cases. |
| R2-2 | A kept partial or read-only view would bring its bar back on every focus change, and a focus check could show a false reload bar. | The missing flag is set for every kept document but feeds `isModified()` only for normal ones. A focus check that finds the path back does nothing. T5 cases added. |
| R2-3 | Qt compares the item's device with HOME, not `XDG_DATA_HOME`, and the postcondition should compare canonical paths. | Both fixed, with a T1 case for a symlinked `XDG_DATA_HOME`. |

**Dispatch header:** `spec_verdict: docs/superpowers/specs/2026-12-02-folder-pane-stage2.md — Umar round 2, verdict: approve`

## Spec note from the S1 output gate (2026-12-02)

**G-1:** collecting documents by identity also matches hard links and bind-mount spellings. After a successful call, only **displaced** documents are acted on: those whose own spelled path no longer exists (`DocumentManager::displacedDocuments`). §3.4 and §3.5 are updated. This tightens the R2-1 rule, and Umar recorded it as his own escape at the spec gate.
