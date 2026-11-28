# Output gate — Scintilla migration Phase A

- **Branch:** `feature/scintilla-phase-a` @ `4ef8ed3`, task base `5347b13` (master 14d95a8 + spec)
- **Gate agent:** Umar · **Result: validated** · 2026-11-28
- **Workstreams:** SA2 step 1 (uthman), SA1 + A5 (ali), SA2 step 2 (uthman), SA3 (abdullah)

## Evidence (gate-run, fresh builds)
- Release 24/24, ASan/UBSan 24/24, 0 sanitizer reports, 0 build warnings.
- Function-length check OK (base 5347b13). No new file over 500 lines (editor_facade.cpp 161, editor_print.cpp 182, editor_driver.h 65); oversize files edited, not rewritten, all smaller or ±7 lines.
- Assertion diff: 37 removed lines = A1 (2) + A4 (35), every pair on the A4 list; no QSKIP/QEXPECT_FAIL added.
- `-functions` diff: only `replaceContentLeavesCleanDocumentClean()` and `editOutsideCaretInsideFoldRevealsIt()` added. crash_test/test_all_features inventories unchanged; CHECK( 127 → 127.
- SA1/SA2/SA3 DoD greps clean apart from the listed exceptions and §5.4 exemptions.
- Uncovered UI paths (print, unmappable replace, status bar, hadith line, highlight toggle, minimap, gutter, plugin API, session) judged equivalent by reading; hadith line and highlight toggle also executed in Qt 6.2.4 harnesses (64 positions, 0 diffs).

## Findings (all minor)
- G-1: §4.2 SA1-additions signatures corrected to the code (`replaceCharacters(const QList<int>&, const QString&)`, `bool lineNumberAreaMousePress(const QPoint&)`). Applied.
- G-2: documentmap scroll-bar hook — carried to SB5 (spec §12).
- G-3: §7.2 step 1 "A1 only" → "A1 and A4". Applied.
- G-4: Phase B test cases for facade-routed UI paths — carried to SB2/SB5 (spec §12).

## Scores
ali 9.5 · uthman 10.0 · abdullah 10.0

Receipts were delivered as agent hand-backs in the orchestrating session (this repo keeps no receipts/ directory); the SA3 hand-back contains the A4 pair listing and the per-file substitution list.
