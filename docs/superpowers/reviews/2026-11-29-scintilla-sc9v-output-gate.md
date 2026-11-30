# Output gate — SC9-V (recorded patch 0003: ASCII fast path in `CountCharacterWidthsUTF8`)

- **Date:** 2026-11-29
- **Gate agent:** Umar
- **Builder:** abdullah
- **Commits:** d830c78, d885314 (base 3a98bf1)
- **Result: validated.** Builder score 9.5.

## Checks (run by the gate)

| Check | Result |
|---|---|
| Patch source and induction argument | holds against the code (`UTF8Classify` returns 1 for bytes < 0x80; `CountChar(1)` adds to `countBasePlane`; entered only at a loop head; `remaining >= 8`); function 23 lines |
| Differential probe, mechanical extraction from the pinned tarball and the tree | 3,000,460 cases, 0 mismatches (ASCII-heavy generator: 2,604,761 fast-path hits); same under ASan/UBSan |
| Negative test (planted masks) | 95,291 and 190,725 mismatches, exit 1 |
| Gate's exhaustive check (length 0–11, six-symbol alphabet) | 435,356,467 cases, 0 mismatches |
| Corpus, LO vs LO + 0003 | 342 of 342 byte-identical, including index total and per-line index hash |
| Vendor reproducibility | tarball run leaves `third_party` clean; pristine + 0003 equals the tree |
| Planted edits | each vendor CTest fails on its own plant |
| Release / strict ASan | 35 of 35 / 35 of 35; sanitizer grep 0; vendored code instrumented |
| `-functions`; inventories; rule-2 checks | identical; unchanged; clean |
| G1 settled, pinned harness, re-run | medians 3,390 ms (load 24–33) and 3,216 ms (load about 18); builder 3,105 ms. All within 15 % → reported miss under §1. Patch effect about −0.97 s. G2: 1,574 ms, pass |

## Findings (minor)

- **F1:** the builder's item 4 did not print the commit of the measured binary. Closed by the gate's re-run (ef37ed2).
- **F2:** U+FFFE and U+FFFF are counted as 1 UTF-16 unit by the index but 3 by `CountUTF16`, and `Editor::utf16Pos` and `LspChangeTracker` mix the two. This predates SC9; logged in spec §12 as a follow-up.
- **F3:** §10.3 item 2 named `SCI_COUNTCODEUNITS`, which never reaches the patch. Spec amended.
