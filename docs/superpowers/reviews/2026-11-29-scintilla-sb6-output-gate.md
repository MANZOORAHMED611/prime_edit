# Output gate — SB6 (integration verification and 1.1.0 release candidate)

- **Date:** 2026-11-29
- **Gate agent:** Umar
- **Builder:** abdullah
- **Branch:** `sb6/integration`; round 1 at 2a7742b, fixes at f4b1f42, 2bd1632 and b1cd3d4
- **Result:** round 1 returned (F1 material; F2 unverified). F2 was waived by the owner (spec §10.3, 191b910). The scoped re-check closed F1 and the minors: **validated.** Builder score 8.12.

## Round 1 (all checks run by the gate)

| Check | Result |
|---|---|
| Release / ASan ctest at HEAD | 36 of 36 / 36 of 36; sanitizer grep 0 |
| Master merge (PR #9) | every added line present; same change ×6; `TabBar::badgeIcon` used for the file and MOD badges; SB5 flat tabs intact; `test_ui_icons` 7 of 7 |
| Rule-2 checks against migration/scintilla | clean; test changes come only from PR #9 |
| `.deb` | Version 1.1.0; Depends = 1.0.2's list plus libqt6core5compat6; no Recommends and no wayland; licence files present; `ldd` clean; `--version` reports 1.1.0; code identical to the HEAD build |
| Rollback rehearsal, re-run | both directions byte-identical; folds 51 of 51 and 49 of 60 (the dropped ones are `} else` lines, change C4) |
| G1 spot check | settled 2,975 / 2,913 / 2,869 ms (median 2,913 at load about 13): passes |
| G4 spot check | +8.4 % against 1.0.2 (within noise and under 15 %) |
| Arabic render, 1.0.2 vs 1.1.0 | 1.0.2 drew Arabic-led lines as RTL paragraphs, never blank, no overlap; 1.1.0 draws them LTR |

## Findings

- **F1 (material):** RELEASE_NOTES claimed 1.0.2 drew Arabic-led lines blank and overlapped mixed lines. Fixed in f4b1f42; closed on re-check.
- **F2 (unverified):** the SC7 (a)–(d) re-run needs xvfb. **Waived by the owner:** patch 0002 is byte-identical to the SC7-V-validated tree.
- **F3, F4 (minor):** the `document.h` L comment; the C1 sentence, emoji font qualifier and Select All line in the release notes. Closed.
- **Integration check items m1, m2, m4:** the word-wrap column note, the cmake comment, the folds note. Closed.
- **Re-check note:** the identity of the measured tree and the package hashes are recorded in `docs/superpowers/receipts/sb6/IDENTITY.md`.

## Integration check (Abu Bakr): ready for cut-over

No blockers. M1 (stale html-docs pages) is being fixed on docs/html-1.1.0. M2 (push the branch and commit the receipts) is done. Follow-ups F1–F9 are recorded for after 1.1.0.
