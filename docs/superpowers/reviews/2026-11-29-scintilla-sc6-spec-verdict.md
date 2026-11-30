# Spec gate — SC6 (recorded Scintilla patch for Arabic-led runs; colour-emoji fallback)

- **Spec:** `docs/superpowers/specs/2026-11-28-scintilla-migration.md`; this change was drafted as "amendment A6" and renamed SC6 per R1-8.
- **Owner decision (Mohammed, 2026-11-29):** carry a patch to vendored Scintilla rather than ship invisible Arabic-led lines; add Noto Color Emoji to the font fallback list.
- **Author:** orchestrator. **Reviewer:** Umar (fresh spawn).

## Round 1: revise (3 blockers, 3 material, 3 minor)

Commit 6799003, spec sha256 `69fe2856…85afd95`.

**Reviewer evidence (Qt 6.2.4 probes in `scratchpad/probe/`):**
- Forcing LTR on the `QTextLayout` alone still ends a pure-Arabic run at x = 0 (`مرحبا بالعالم`: advance 101.6, last position 0). ` نداء` ends at 8 px instead of 39.
- Interior positions are non-monotonic, while Scintilla's `LineLayout::FindBefore` (`PositionCache.cxx:273`) binary-searches them.
- QPainter's default layout direction is Auto, so `drawText` paints an Arabic-led run as RTL: `//` is not at the left (106 differing pixels); with LTR forced it is (0 differing pixels).

| ID | Severity | Finding | Required change |
|---|---|---|---|
| R1-1 | blocker | The prescribed mechanism (LTR text option) fails for runs ending inside an RTL item | State a contract: monotonic positions, last position = `WidthText` ± 1 px, same position for every byte of one character; the patch accumulates shaped LTR advances |
| R1-2 | blocker | Measuring only would disagree with drawing (Auto direction) | The four base `DrawText*` functions paint with an LTR base direction |
| R1-3 | material | Logical caret order inside RTL runs is unlisted | §3.7.2 row R6; R1 notes the fix |
| R1-4 | material | `test_s5_rtl` accepts a 50 % shortfall, non-monotonic positions and mirrored drawing; it is missing from §5.5 | Seven cases (width ± 2 px, monotonic, hit-test round trip, caret and selection end, draw order, emoji row, R1 reference); §5.5 row |
| R1-5 | blocker | No task, owner, DoD or ownership row | §10.1 rows; §10.3 tasks SC6-T (ali) and SC6-V (abdullah); merge order |
| R1-6 | material | Patch mechanics unstated (tool, `-p`, fuzz, backups, order); nothing proves the patch is in the tree | Exact `patch` invocation; fail on `.orig`/`.rej`; `vendor_patches` CTest; reproducibility receipt; `SCINTILLA_PIN` patch section; bump procedure |
| R1-7 | minor | Emoji fallback belongs in §3.6; order, test and absent-font behaviour unstated | Moved to §3.6 with all three |
| R1-8 | minor | "A6" collides with §5.4's assertion-amendment IDs | Renamed SC6; §5.4 note added |
| R1-9 | minor | No blast-radius or rollback line | §6 and §7.3 lines added |

Rubric: items 2, 7 and 8 pass; 1, 3 and 6 are blockers; 4 and 5 are concerns.

**Dispatch rule:** no SC6 work is dispatched until a re-check returns approve. The re-check reads only the fixes to R1-1 through R1-6. R1-7 through R1-9 are notes, applied.

## Round 1 fixes

All nine findings were applied verbatim in the commit that adds this file.

## Round 2 (scoped re-check of R1-1 to R1-6): approve

Reviewed at 7aa97e3, spec sha256 `fdbf5923…b0531c`.

**Status:** R1-1 to R1-6 are all closed, and no fix introduced a blocker.

**Reviewer evidence:**
- The four DrawText functions exist at `PlatQt.cpp` 604, 632, 720 and 748; the Clipped variants call them.
- MeasureWidths has three code-page branches.
- `SetBidirectional` is a no-op on Qt (`Editor.cxx:7443-7445`).
- GNU patch 2.7.6 was run with the stated flags. The forward apply exits 0; re-applying exits 1 and leaves a `.rej`, which the checks catch. `vendor_patches` exits 0 on a patched tree and 1 on an unpatched or edited tree.

**New minor findings, all applied in the next commit:**
- **R2-1:** case 4 could not fail as written (caret compared with itself), and Select All on the fixture ends on line 3. Line-end x is now defined independently, and the case selects line 1.
- **R2-2:** case 7 (and an LTR-led emoji row) pass on the base, so "all cases fail first" could not be met. Cases 1–6 now fail first and case 7 passes on both; the emoji row is Arabic-led.
- **R2-3:** `patch -R` blocks on a terminal prompt when a patch is missing. The command now uses `-f`, and the spec forbids `-t`/`--batch` (it gives a false pass).
- **R2-4:** a missing full stop in R1.

Every SC6-T and SC6-V brief carries: `spec_verdict: docs/superpowers/reviews/2026-11-29-scintilla-sc6-spec-verdict.md — Umar round 2, verdict: approve`.
