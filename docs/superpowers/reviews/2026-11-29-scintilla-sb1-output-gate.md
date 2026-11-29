# Output gate — SB1 (TextBuffer, Document, load and save)

- **Date:** 2026-11-29
- **Gate agent:** Umar (did not author the work)
- **Builder:** uthman
- **Branch:** `sb1/textbuffer` at c4b570c, base `migration/scintilla` a92dcec
- **Spec:** `docs/superpowers/specs/2026-11-28-scintilla-migration.md` §3.2–3.5, §4.1, §10.3 SB1
- **Result: validated.** Builder score 8.90.

## Verification (run by the gate in fresh build directories)

| Check | Result |
|---|---|
| Release ctest | 28/28 |
| ASan/UBSan ctest | 28/28; sanitizer grep 0 |
| Strict re-run (`halt_on_error=1`, `detect_leaks=1`, `ctest -V`) | 28/28; grep over the full log 0 |
| Function length (`--base a92dcec`) | OK |
| Removed-assertion / added-QSKIP greps | empty / empty |
| `-functions` diffs (22 suites + tst_markdown) | identical |
| crash_test, test_all_features inventories; `CHECK(` count | unchanged; 127 vs 127 |
| writeAtomic, writeDirect, reserveSpace, restoreOriginal + 4 helpers | byte-identical to a92dcec |
| Split 93887ff | pure move (line-multiset check) |
| 40 MiB save peak RSS delta | 0 KiB (instrument checked: a 40 MiB copy shows 41092 KiB) |
| 100mb.json load (Release) | 1387 / 1389 / 1376 ms vs 2500 ms target |
| Failing first at 78a1f28 | 21 of 23 S1 cases fail; 8a fails on a92dcec |
| Differential load→save, base vs SB1, 253 files | identical results; 249 saved files byte-identical |
| P1.11 / P1.12 strace receipts | reproduced |

DoD items 1–7: all evidenced.

## Findings

- **F1 (minor):** the UTF-8-BOM save fast path made two copies (`document.cpp:201`; §3.4 step 2 pins one), plus a prepend copy at :203. Sent to the builder as a note; fixed in cba190b (test f7b666b failing first: 81,564 KiB peak → 40,476 KiB after). Re-check by the orchestrator: diff reviewed (one copy via `fromRawData`; BOM written into the `convertEols` output). New helper header `tests/regression/s1_support.h` ratified (keeps `test_s1_buffer.cpp` under 500 lines).
- **F2 (minor):** c4b570c added files outside the §10.1 ownership table (P1.11 driver, `scratch_env.sh`, a non-suite CMake target). **Ratified by the orchestrator:** they serve DoD 6 and are `EXCLUDE_FROM_ALL`.

## Interim observations (until SB2 lands)

- **O1:** in the old editor, `saveEditor` syncs before the PartialView refusal, and reload/re-encode push whole-file text for LargeFile documents. Nothing reaches disk. Forwarded to SB2. **No release may be cut from `migration/scintilla` between the SB1 and SB2 merges.**
- **O2:** each save's `replaceContent` is one undo step; memory may grow by up to 2× the document size per save until SB2 (inferred, not measured).
- **O3:** from SB2 on, the ASan run uses `UBSAN_OPTIONS=halt_on_error=1` and greps a `ctest -V` log, so UBSan reports from passing tests are visible.
