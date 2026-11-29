# Spec gate — SC7 (X11 PRIMARY-selection cap; secondary selection colour)

- **Origin:** SB5 output gate, finding F2. Under xcb, Select All on a 60 MiB view retained +174,872 KiB, because `ScintillaQt::ClaimSelection` copies the whole selection to PRIMARY.
- **Author:** orchestrator. **Reviewer:** Umar (fresh spawn).

## Round 1 (commit cc9d33e): revise

No blockers; 3 material and 3 minor findings.

| ID | Severity | Finding | Applied change |
|---|---|---|---|
| R1-1 | material | `primarySelection=false` makes Scintilla draw the secondary selection colour, opaque grey `#b0b0b0`, which `applyTextChrome` never sets. This already happens today whenever another application owns PRIMARY: an unlisted regression, unreadable on dark themes | Selection-colour bullet; contract (e); new task SC7-T (ali) |
| R1-2 | material | A large selection after a small one leaves the stale small PRIMARY in place, and `clear()` must not wipe another application's PRIMARY | Release only if `ownsSelection()`; Effects corrected; contract (d) |
| R1-3 | material | 16 MiB had no derivation; the per-keystroke copy cost at the cap was unmeasured | "Why 16 MiB" and "why not lazy" bullets; contract (f) with a stop-and-amend rule |
| R1-4 | minor | (b) was manual; the cap boundary was untested | (b) and (c) use xclip, exactly 16 MiB and 16 MiB + 1 byte; inputs driven by xdotool |
| R1-5 | minor | §6, §7.3 and SB6 missed SC7; SC7-V had no verification line or merge order | All added |
| R1-6 | minor | The F3 release-notes item had no DoD owner | SB6 release-notes item extended |

Rubric: direction, tier and domain pass; simplicity, contracts, test strategy, blast radius and breakdown were concerns, now addressed.

**Re-check scope:** R1-1, R1-2 and R1-3 only.

## Round 2 (scoped re-check of R1-1, R1-2, R1-3): approve

Reviewed at f98de29, spec sha256 `97a3c85a…db47b56`.

**Status:** all three are closed and checked against the source, and no fix introduced a blocker.
- **R1-1:** confirmed against `EditView.cxx:872-873` and 893, `ViewStyle.cxx:188` and `themestylemap.cpp:125-134`. All 9 themes set `selectionBackground`. No selection-text colour is set anywhere, so the back colour alone is enough.
- **R1-2:** `clear()` emits `selectionChanged`, and the slot sets `primarySelection = false`, consistent with the patch.
- **R1-3:** 174,872 KiB / 60 MiB × 16 MiB ≈ 45.5 MiB; `MEDIUM_FILE_THRESHOLD` = 20 MiB (`document.h:46`).

**New minor notes, both applied:**
- **R2-1:** Select All on a 16–20 MiB Small file is over the cap; the wording now says so.
- **R2-2:** the citation is `EditView.cxx:872-873`.

SC7-V and SC7-T briefs carry: `spec_verdict: docs/superpowers/reviews/2026-11-29-scintilla-sc7-spec-verdict.md — Umar round 2 (scoped re-check), verdict: approve`.

## Amendment under the approved (f) rule (2026-11-29)

SC7-V measured contract (f) failing at 16 MiB: one Shift+Right took a median of 72–82 ms and a maximum of 92–103 ms under xcb, against the 50 ms limit; the base without the cap is 76 ms. The approved spec says: "If (f) fails, SC7-V stops and reports, and a spec amendment lowers the cap". The cap is lowered to **8 MiB**, the largest swept value with clear margin (median 21 ms, maximum 33 ms). This is a parameter change under an already-approved rule, so the SC7 output gate checks it rather than a new spec round.

The base memory figure is corrected to the measured range: SC7-V saw +122,884 kB three times; the SB5 gate saw +174,872 KiB.

**Second amendment under the same rule:** at 8 MiB, contract (f) failed in 4 of 12 runs, each time on the first, cold copy (43–73 ms). The base pays the same cost, and the machine was heavily loaded. The cap is lowered to **4 MiB** rather than relaxing (f). The SC7 output gate checks it. If (f) fails again at 4 MiB, the stop rule applies and the orchestrator reports options to the owner instead of amending again.
