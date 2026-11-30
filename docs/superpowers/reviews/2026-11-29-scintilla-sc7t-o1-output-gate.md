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

## Addendum: the CI ASan failure, and SC8 (2026-11-29)

**Failure.** After this gate, CI's ASan job failed S4 case 8 twice (+1,880 KiB against 1 MiB). The slim bar (O1) doubled the test's visible viewport, and ASan's quarantine holds freed paint memory, which scales with the viewport.

**First attempt, 0df1026 (`SC_CACHE_PAGE`): rejected by Umar's re-check.**
- CI still read +1,380 KiB.
- The commit's claim "Notepad++ does the same" was false: Notepad++ keeps the default `SC_CACHE_CARET`.
- It costs up to +157 MiB on files with long lines.

**Fix, spec change SC8 / amendment A6 (spec-gated and approved):**
- 6762b52 reverts 0df1026.
- 642dcfa wraps case 8's unchanged `delta < 1024` assertion in `#ifdef PRIMEEDIT_TIMING_ASSERTS`, with an ASan `#else` bound of `delta < 32768` KiB.
- Both CI jobs now verify the define on the `test_s4_views` target.

**Evidence.**
- Builder, local: Release +0 KiB; strict ASan +552 KiB in the suite, +1,064 and +1,132 KiB alone.
- CI run 46312563352 on 67cc3c3: build and asan green; the flags.make checks print the expected lines.

**Scoped re-check: validated, 9.5.** F1 and F2 are closed. PR #17 merged as fcf5836. Minor: CI's `--output-on-failure` hides passing output, so the delta figures come from the builder's local run.
