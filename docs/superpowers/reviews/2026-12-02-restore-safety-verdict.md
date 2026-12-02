# Spec gate: restore safety (remote leftovers, draft U+FEFF)

Spec: `docs/superpowers/specs/2026-12-02-restore-safety-remote-and-feff.md`

## Round 1 — Umar, 2026-12-02 — verdict: revise

Spec at ec0c1e6 (sha256 8d18393c…3973f). Rubric: direction, simplicity, tier pass; contracts, tests, blast radius, breakdown concerns. C1–C5 checked against the code and hold; C3/C4 measured on Qt 6.2.4.

| id | severity | finding | applied in 272ae4a |
|---|---|---|---|
| R1-1 | material | T1/T3 could not test main.cpp's order (main.cpp is outside the test library) | S1 adds `MainWindow::restoreStartupState()` in the library; main.cpp and T1/T3 call it |
| R1-2 | material | Qt drops one raw leading U+FEFF only in strings with no escape; T4/T5 fail-on-base claims wrong | §1/§2 restated to the measured behaviour; T4/T5 cases split into failing vs guard |
| R1-3 | minor | rollback: 1.1.6 keeps an escaped `﻿` on first read | §6 restated |
| R1-4 | minor | QEXPECT_FAIL is at line 244 | S5 cites 218-226 and 244 |
| R1-5 | minor | remove-or-wrapper left open; test_c2_remote invokes it by name | kept as thin wrapper |
| R1-6 | minor | no owner, no commands | owner Uthman; exact ctest commands in §5 |

## Round 2 (scoped re-check): Umar, 2026-12-02, verdict: approve

Spec at 272ae4a (sha256 07dc5894…bcc15). Umar read only the fixes. R1-1 through R1-6 are closed, and a grep finds no literal U+FEFF in the spec.

One new minor finding, R2-1: the §5 intro contradicted the revised test table. Applied as a note, with no re-submit.

`spec_verdict: docs/superpowers/specs/2026-12-02-restore-safety-remote-and-feff.md — Umar round 2, verdict: approve`

## Output gate — Umar, 2026-12-02 — PR #60 at 8637234 — validated (9.6)

No blocker or material findings. Umar re-ran the fail-before checks on 958edde (with the stub shown to match 1.1.6), the full Release ctest (67/67) and ASan/UBSan (19/19, 0 reports). He also checked end to end that drafts written by 1.1.7 restore exactly through 1.1.6's `restoreDrafts`.

| id | severity | finding | outcome |
|---|---|---|---|
| m1 | minor | raw U+FEFF in a test comment | fixed in the follow-up commit |
| m2 | minor | test commit 12f6f59 does not compile alone | disclosed; noted in the merge message |
