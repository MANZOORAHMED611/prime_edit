# Spec gate — SC8 (S4 case 8's peak-RSS assertion gated like the timing asserts; amendment A6)

- **Author:** orchestrator. **Reviewer:** Umar.
- **Origin:** PR #17. The slim notification bar (O1) doubled S4 case 8's visible viewport. Freed paint memory held in ASan's quarantine then pushed the ASan delta over 1 MiB in CI (+1,880 KiB), while Release measures +0 KiB. `SCI_SETLAYOUTCACHE(SC_CACHE_PAGE)` was tried and rejected: CI still measured +1,380 KiB, Notepad++ does not set it, and it costs up to +157 MiB on files with long lines.

## Round 1 (commit 2f699df): revise (5 material, 4 minor)

| ID | Severity | Finding | Applied change |
|---|---|---|---|
| SC8-1 | material | Contradicted §5.4, which is the only list of assertion changes | §5.4 row A6; §5.4 sentence allows SC → A routing |
| SC8-2 | material | A preprocessor guard weakens an assertion without the rule-2 grep seeing it | Fourth rule-2 check and a §10 guard grep |
| SC8-3 | material | The scope was an open class of assertions | Closed to S4 case 8 only; S1 case 2 named as staying unconditional |
| SC8-4 | material | ASan kept no R1-9 assertion | `#else` bound `delta < 32768` KiB: 17× above the noise, about 4× below a selection-sized QString |
| SC8-5 | material | No task, and no obligation to revert 0df1026 | §10.3 SC8 task with the revert in its DoD |
| SC8-6 | minor | CI checks the definition on prime-edit-core only | SB0 DoD extended to `test_s4_views.dir/flags.make` |
| SC8-7 | minor | Figures were misattributed and mixed in units | Corrected; Notepad++ evidence cited |
| SC8-8 | minor | §3.8.8, §5.5 and §5.6 contradicted the gating | Updated |
| SC8-9 | minor | No rollback line | §7.3 line added |

**Re-check scope:** SC8-1 to SC8-5.

## Round 2 (scoped re-check of SC8-1 to SC8-5): approve

Reviewed at 77f09f4, spec sha256 `7f5492e1…ef30af`.

**Status:** all five are closed, and no fix introduced a blocker.
- **SC8-2:** the guard grep was checked on a sample diff. It flags `#ifdef`, `#else` and `#endif`, and skips `#include`.
- **SC8-4:** the `#else` assertion is a new, declared assertion; the rule-2 removed-line grep stays clean.

**New minor notes, both applied:**
- **SC8-10:** the A6 row now sits inside the §5.4 table, under A5.
- **SC8-11:** the guard check now also allows the rule-4 `PRIMEEDIT_TIMING_ASSERTS` guards of new cases.

The SC8 task brief carries: `spec_verdict: docs/superpowers/reviews/2026-11-29-scintilla-sc8-spec-verdict.md — Umar round 2, verdict: approve`.
