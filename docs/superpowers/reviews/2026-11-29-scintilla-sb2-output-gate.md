# Output gate — SB2 (Editor on ScintillaEdit)

- **Date:** 2026-11-29
- **Gate agent:** Umar (did not author the work)
- **Builder:** ali
- **Branch:** `sb2/editor` at 4d2babd (gate), follow-ups to f36599c. SB2-only base 0a52f41 (SB1 tip); spec-block base a92dcec.
- **Spec:** `docs/superpowers/specs/2026-11-28-scintilla-migration.md` §3.3, §3.6, §3.7, §4.2–4.4, §5.1, §10.3 SB2
- **Result: validated.** Builder score 8.16.

## Verification (run by the gate in fresh build directories)

| Check | Result |
|---|---|
| Release build / ctest | 0 warnings / 29 of 29 |
| ASan/UBSan, strict (`halt_on_error=1`, `detect_leaks=1`, `ctest -V`) | 29 of 29; sanitizer grep 0 |
| Function length; file sizes | OK; largest file 366 lines |
| Removed-assertion / added-QSKIP greps (bases 0a52f41 and a92dcec) | empty / empty |
| `-functions` diffs (24 suites + tst_markdown) | identical |
| Inventories; `CHECK(` count | unchanged; 127 vs 127 |
| Failing first at dd58f1d | 9 passed, 19 failed |
| Case 8b on Phase A base f085a51 | fails (26215 vs 786433) |
| 100mb.json open → first paint (Release, 3 runs) | 2,145 / 2,147 / 2,234 ms vs 2,500 ms target |
| `SCI_DOCUMENTEND` on 100mb.json | 0 ms vs 200 ms |
| SB0 probe (b) | passes, so no `KeyChordDispatcher`; `keychords` grep empty |
| `editorids.h` vs §4.4; LexerCatalog vs §3.6 | all numbers match; 77 lexers, all present in vendored Lexilla |

DoD items 1–8: all evidenced. [UNVERIFIED] C3, 18 and 38: resolved.

SB1 gate observations O1 and O2 are both **closed**. `syncToDocument` is a no-op; reload and reopen re-attach the editor and push no whole-file text; the undo count stays at 1 across 10 saves. The hold on releasing from `migration/scintilla` lifts once SB2 merges.

## Findings (all minor; applied by the builder)

- **F1:** View → Word Wrap wrapped LargeFile views. Fixed in de7bdf9, with test 6fc5d6e committed failing first (wrap mode 1, expected 0).
- **F2:** c40fd30 deleted `linenumberarea.*` while other files still referenced it, so that commit does not build. History is not rewritten; every later commit builds.
- **F3:** a `lexercatalog.cpp` comment wrongly said trailing blank lines stay outside a fold. Corrected in 479410d; the behaviour is SB3's decision.
- **F4:** the row 14 Alt+drag rectangle and rectangle delete were untested. Added in f36599c.

Re-check by the orchestrator: the F1 diff was reviewed. The builder reports Release and strict ASan 29 of 29, sanitizer grep 0, and function length OK at f36599c.

## Declared deviations (rulings)

1. **The first view on a clean document empties the undo history.** Accepted. **Forward to SB5:** on Move to Other View, create the new Editor before deleting the old one, or save → move → undo loses history (C6).
2. **`isContentModified()` is approximated.** Ratified by the orchestrator. Its only reader is a test helper.
3. **`runSyncedEdit(Preserve)` blocks Document signals.** Accepted.
4. **Auto-close stays in `keyPressEvent`.** Accepted; it matches the old editor.
5. **The bracket jump puts the caret just after the match.** Accepted; it matches the old editor. Spec §3.7.1 row 28 is amended in this commit.
6. **The S2 suite is split with `target_sources`.** Ratified by the orchestrator.
7. **Interim look until SB3.** Accepted. The arrow fold markers carry out Mohammed's 2026-11-28 request for a modern, sharper look; the orchestrator's SB2 brief passed that request on.
