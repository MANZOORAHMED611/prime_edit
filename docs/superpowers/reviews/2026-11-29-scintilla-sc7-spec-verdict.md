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

## Re-check

Pending.
