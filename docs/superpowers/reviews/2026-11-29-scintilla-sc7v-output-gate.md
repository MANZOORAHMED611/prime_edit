# Output gate — SC7-V (X11 PRIMARY-selection cap, 4 MiB)

- **Date:** 2026-11-29
- **Gate agent:** Umar (did not author the work)
- **Builder:** abdullah
- **Commit:** 4c2a1dd on 292906a
- **Result: validated.** Builder score 8.8.

## Verification (run headless by the gate)

| Check | Result |
|---|---|
| Scope | 5 files: patch 0002, the vendored `ScintillaQt.cpp`, MANIFEST, SCINTILLA_PIN, upstream draft; no src/ or tests/ |
| Release / ASan ctest | 34 of 34 / 34 of 34; sanitizer grep 0 |
| Vendor script from the pinned tarballs | 0001 then 0002 applied, 264 files; `git status --short third_party` empty |
| §7.3 rollback (delete 0002, re-run the script) | `third_party` identical to base 292906a |
| Planted edits | `vendor_manifest` and `vendor_patches` each fail alone; both pass after revert |
| `ClaimSelection` | 23 lines; cap `sel.Length() > 4 MiB`, no copy; releases PRIMARY only if `ownsSelection()` (foreign PRIMARY safe); at or under the cap, byte-identical to upstream |
| Greps, inventories, `-functions` | unchanged |
| Conflict with SC7-T (PR #17) | none; disjoint files |

## xcb receipts

Judged from the builder's logs and scripts, not re-executed. The owner asked that no test windows open on his desktop. The logs prove which binary produced each result: the base puts 62,914,560 and 4,194,305 bytes into PRIMARY; the patched build pins the cap at exactly 4 MiB.

| Receipt | Base | Patched |
|---|---|---|
| (a) Select All on 60 MiB | +122,884 kB | 0 kB |
| (b) exactly 4 MiB / 4 MiB + 1 | claimed / claimed | claimed / no data |
| (c) Ctrl+C of 4 MiB + 1 | 4,194,305 bytes on CLIPBOARD | 4,194,305 bytes on CLIPBOARD |
| (d) 10 bytes, then Select All 60 MiB | vacuous | PRIMARY empty |
| (f) 12 runs | — | first keystroke 24.6–29.9 ms, median 5.1–14.4 ms, 0 of 12 over 50 ms; retained 8.7–9.0 MB after the first copy, up to 12.4 MB after 20 |

Remediation for the xcb items: the SB6 G1 re-run already scheduled in the spec.

## Findings (minor)

- **F1:** the 8 MiB first-copy figure was quoted as "43–73 ms". The first keystrokes were 43.0–56.4 ms; 72.6 ms was a later keystroke. Corrected in the upstream draft and spec §3.8.8 in this PR. The patch's code comment still says "up to 72 ms". Correcting it would mean regenerating the patch and manifest, so it is deferred to the next Scintilla bump.
- **F2:** the logs do not print the binary path, commit or platform line. SB6 G1 must print them.
- **F3:** (f) used in-process `QTest::keyClick` on xcb, not xdotool. This is a recorded deviation, consistent across all three cap measurements.
- **F4:** retained memory is recorded both after the first keystroke and after 20 keystrokes (table above).
