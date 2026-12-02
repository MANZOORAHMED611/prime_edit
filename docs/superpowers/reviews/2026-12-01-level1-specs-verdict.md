# Spec gate verdict: recovery-file retirement and dead code (2026-12-01)

**Reviewer:** Umar · **Rounds:** 1 (revise, revise) + scoped re-check (approve, approve)

| Spec | Round 1 | Re-check |
|---|---|---|
| `docs/superpowers/specs/2026-12-01-retire-recovery-files.md` | revise: 0 blocker, 2 material (T1/T2/T5 would not fail on b53bce2; clamp tests over-removed), 4 minor | **approve** |
| `docs/superpowers/specs/2026-12-01-dead-code-wire-or-remove.md` | revise: 1 blocker (slugged theme names break the theme↔file link), 5 material (C1 persistence model, C4 foldAt header-only, minimap not inert, dialog has no Apply/Cancel, no stacking/DoD), 2 minor | **approve** |

All round-1 findings were fixed in commit 24c79c8 and confirmed in the re-check.
One design change came out of the fixes: an existing `recovery/` directory is still tightened to 0700.

Brief headers:
- `spec_verdict: docs/superpowers/specs/2026-12-01-retire-recovery-files.md — Umar round 2, verdict: approve`
- `spec_verdict: docs/superpowers/specs/2026-12-01-dead-code-wire-or-remove.md — Umar round 2, verdict: approve`

Open questions at dispatch (defaults applied, Mohammed may override):
- Dead-code Q1: R3 (hadith/schema chain) is NOT removed until he says yes.
- Recovery Q1: option A, leave existing files.
- Dead-code Q2: named sessions deferred.
