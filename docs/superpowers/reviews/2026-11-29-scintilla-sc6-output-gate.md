# Output gate — SC6 (recorded Scintilla patch for Arabic-led runs; colour-emoji fallback)

- **Date:** 2026-11-29
- **Gate agent:** Umar (did not author the work)
- **Builders:** abdullah (SC6-V, patch), ali (SC6-T, tests and emoji)
- **Branch:** `sc6/rtl-tests` at 086d226 (gate); base ce4047e
- **Spec:** §3.9 SC6, §3.6, §3.7.2 R1/R6, §10.3 SC6-T and SC6-V
- **Result: validated.** SC6-V (abdullah) 9.60; SC6-T (ali) 10.00.

## Verification (run by the gate)

| Check | Result |
|---|---|
| Release / ASan ctest at head | 33 of 33 / 33 of 33; sanitizer grep 0 |
| Function length | OK in `src/`. PlatQt.cpp measured by hand: MeasureWidths 48, MeasureWidthsUTF8 29, helpers 12–26, DrawText* 14–16 |
| Assertion greps; inventories; `-functions` | empty; unchanged; only the new `colourEmojiFallbackRegisteredLast` |
| Failing first on ce4047e (tests only) | `test_s5_rtl` 3 passed, 27 failed (cases 1–6 fail, case 7 passes); emoji case fails |
| `vendor_scintilla.sh` from the pinned tarballs, run twice | patch applied, 264 files, exit 0; `git status --short third_party` empty both times |
| Planted failures | a duplicate patch exits 1 (`.rej` before the manifest); drifted context exits 1 |
| `vendor_patches` / `vendor_manifest` on planted edits | each fails (5 plants); `-f` with no `-t`; no hang under a pty |
| Builder contract probe, against gate-built libraries | 42 failures on the base, 0 patched (UTF-8, cp1256, DBCS 932) |
| Gate probe: 4 fonts × 14 RTL strings × 2 APIs (harakat, lam-alef, RLO/RLI, Hebrew, Arabic-Indic digits) | 112 failures on the base, 0 patched; 48 long mixed runs end exactly at WidthText and are monotonic |
| Pure-LTR text, 104 cases | positions identical to 4 decimal places; screen pixels byte-identical (Xephyr) |
| Speed (`MeasureWidthsUTF8`) | LTR within noise (10 000 B ASCII 54.8 → 56.1 ms); 300 B mixed 565 → 292 µs |
| Screenshots | Arabic-led lines draw and join; `//` stays at the left; 🎉 renders in colour; caret at line end; selection follows logical order (R6) |

DoD: all SC6-T and SC6-V items evidenced.

## Findings

- **F1 (minor, SC6-V):** the `SCINTILLA_PIN` upstream line pointed at a session-only scratch path containing a local username. Fixed in the orchestrator's chore commit: the draft now lives at `docs/superpowers/upstream/scintilla-qt-ltr-text.md` with the path scrubbed, and the pin reads "not yet reported … filing needs the owner".
- **F2 (minor, spec):** R6 now notes that a click inside a ligature can land on either character.
- **F3 (minor, spec):** the gate measured that split runs no longer overlap. R1 and the §3.9 Scope wording are updated.
- **O1:** re-merge with `migration/scintilla` 0f3582b (SB5). The suite-list conflict was kept as both entries; Release 34 of 34 on the merged tree.

Declared deviations, all accepted:
- the per-direction-piece method with override scaling;
- the upstream report is drafted, not filed;
- Noto Naskh's zero-advance alef;
- cp1256's zero-width character, present before and after the patch.

**Upstream filing** is an external action and waits for the owner.
