# Spec gate — SC9 (recorded patch 0003: ASCII fast path in `CountCharacterWidthsUTF8`)

- **Author:** orchestrator. **Reviewer:** Umar.
- **Origin:** SB6's G1 miss and uthman's perf/large-open profile. Owner decision 2026-11-29: LO1 + LO2 + SC9.

## Round 1 (commit 4e9b092): revise (3 material, 5 minor)

Reviewer's source check (R1-5): the equivalence claim holds.
- `CountWidths` has only `countBasePlane` and `countOtherPlanes`.
- `CountChar(n)` increments `countOtherPlanes` only for n == 4.
- `UTF8Classify` returns 1 for bytes < 0x80.
- `memcpy` into `uint64_t` is safe, and the read stays in bounds.
- No overlap with 0001 or 0002.

| ID | Severity | Finding | Applied change |
|---|---|---|---|
| R1-1 | material | The 2.89 s figure is first paint; G1 is settled time on the §5.6 instrument; the pass rule was undefined | DoD item 4: G1 settled time; `measure_open.sh` under xvfb if installed, else SB6 harness `settled_ms` (owner forbids visible windows); median of 3 ≤ 3.0 s; 15 % rule; G2 too |
| R1-2 | material | Uniform random bytes almost never run the fast path; the function is in an anonymous namespace | Mechanical extraction; three generators including ASCII-heavy; edge cases; hit count printed; corpus u16 check |
| R1-3 | material | "F1/F2" clash with follow-ups F1 and F2; no task entry | Renamed LO1/LO2; §10.3 LO1 + LO2 task with DoD |
| R1-4 | minor | SC9-V does not need to wait for LO1 + LO2 | Base independent; only item 4 needs all three |
| R1-5 | minor | The induction step and the patch path format were unstated | Contract and Change text added |
| R1-6 | minor | Stale "being profiled" sentences in §12 | Removed; the cut-over condition is stated |
| R1-7 | minor | Evidence attribution and load range | Fixed; index timings marked as probe output, not committed |
| R1-8 | minor | §6 was missing 0003 | Added |

**Re-check scope:** R1-1 to R1-3.

## Round 2 (scoped re-check of R1-1 to R1-3): revise on R1-1

Reviewed at bd89c36, spec sha256 `070ad7e2…dabdade9d`.

| ID | Status |
|---|---|
| R1-2 | closed |
| R1-3 | closed |
| R1-1 | open |

**Why R1-1 stayed open.** The harness substitution is acceptable in principle. But `settled_ms` counts from launch, and SB6's invocation gives about 10 s for a 4.9 s open, so the pass rule was still undefined.

**Required change, from the reviewer:** pin the invocation to `peb_run.sh OUT BIN "settle:4000,120000;sb;exit" <file>`; quiet 4000 ms; read the first settled event; paste the `sb` line count; record that only viewport paints are counted; use the same invocation for G2. The reviewer wrote: "Making the R1-1 change closes it."

The author applied that change verbatim, together with the minor u16 naming note, in the commit that adds this text.

**Status:** no approval yet. Under the review protocol, no approve after the re-check escalates to Mohammed with both positions. Escalated on 2026-11-29. The author does not dispute the reviewer's position and has applied the required change.

## Owner decision on escalation (2026-11-29)

Mohammed approved SC9 as amended in 1d8bd3a, which applies the reviewer's R1-1 change verbatim, when asked after round 2: "Approve SC9 now". **Verdict: approve (owner, on escalation).**

SC9-V and LO1 + LO2 briefs carry: `spec_verdict: docs/superpowers/reviews/2026-11-29-scintilla-sc9-spec-verdict.md — Umar round 2 + owner approval on escalation, verdict: approve`.
