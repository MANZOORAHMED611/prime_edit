# Output gate — SC7-T (secondary selection colour) and O1 (notification bar height)

- **Date:** 2026-11-29
- **Gate agent:** Umar (did not author the work)
- **Builder:** ali
- **Branch:** `sc7/selection-colour` at c5a35d0; base 68b739b
- **Result:**
  - **O1: validated.**
  - **SC7-T: code validated.** One DoD item, the > 8 MiB Select All screenshot, depends on SC7-V landing. It is closed by one Xephyr screenshot after SC7-V merges, or in the SB6 SC7 receipt run. Umar's ruling: the merge is not held.
- **Builder score:** 9.60. Constraint adherence is 8 because build directories were left in the worktree; the orchestrator has since removed them.

## Checks (run by the gate)

| Check | Result |
|---|---|
| Failing first at 7f2002d | secondary colour 0xffb0b0b0 vs 0xfffae0cc; bar 401 px vs 42 px limit |
| Release / strict ASan | 34 of 34 / 34 of 34; sanitizer grep 0 |
| Function length; greps; inventories; `-functions` | OK; empty; unchanged; only the two new cases |
| Pinned literals | `ViewStyle.cxx:187` (0xb0), `EditView.cxx:872-873`; 9 `Theme::*` statics covered |
| Bar root cause | the bar and the horizontal QSplitter are both Preferred vertically in a QVBoxLayout without stretch (probe: splitterV=5) |
| Clipping probe at 1× and 1.7× | bar height equals sizeHint for info, choice, 2-line, 3-line and wrapped notices; nothing clipped |

## Findings

- **F1 (minor):** build directories were left in the worktree. Removed.
- **F2 (minor, migration regression; follow-up before 1.1.0):** `theme.selectionForeground` is unused since the migration. 1.0.2 drew selected text in HighlightedText, while Scintilla keeps the syntax colours, so Notepad++ green and grey sit on `#0078d7` with low contrast. Follow-up task dispatched.
- **F3 (minor, pre-existing):** the notice label has word wrap off, so a long notice widens the window. Included in the follow-up.
