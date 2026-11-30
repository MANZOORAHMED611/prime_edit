# Output gate — LO1 + LO2 (load-path fixes for G1)

- **Date:** 2026-11-29
- **Gate agent:** Umar
- **Builder:** uthman
- **Branch:** `perf/large-open` (98ae26b, bdfb885, a2e9087; base 06a30a4)
- **Result: validated.** Builder score 10.0.

## Checks (run by the gate)

| Check | Result |
|---|---|
| LO1 correctness (CharsetDetector read in full) | For strictly valid, NUL-free bytes the detector can return only UTF-8 or UTF-8-BOM: FF/FE BOMs are rejected by strict validation, 00 00 is excluded by the NUL guard, `detectUtf16` needs NULs, and the legacy branches run only after `isValidUtf8` fails. Pure ASCII and empty files give UTF-8 on both paths. Reusing the verdict is safe. |
| Regression: an invalid file still runs the detector | The cp1252 and overlong cases are present; removing the validity check makes the test fail |
| Mutations | 4 of 4 killed: no NUL guard, no validity check, and two LO2 block-boundary off-by-ones |
| 342-file equivalence, base vs head (committed code) | identical: encoding, EOL, flags, view, mode, buffer hash, atomic and direct save bytes |
| Release / strict ASan | 35 of 35 / 35 of 35; sanitizer grep 0 |
| Function length; rule-2 checks; `-functions`; inventories | OK; clean; only the two new guard cases; unchanged. writeAtomic and writeDirect untouched |
| Timing spot-check, first paint, offscreen | 500 MB: 5,198 and 4,628 ms (base) → 3,755 and 3,780 ms (head); 100mb.json median 1,543 → 1,396 ms |

Observations, not corrections:
- **O1:** LO2's corpus parity is shown indirectly; the direct evidence is a unit test against `std::count`.
- **O2:** a pure-performance change cannot fail first; the killed mutations stand in for it (accepted).
