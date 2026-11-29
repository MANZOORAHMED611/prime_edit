# Output gate — SB5 (views, MainWindow, notices)

- **Date:** 2026-11-29
- **Gate agent:** Umar (did not author the work)
- **Builder:** ali
- **Branch:** `sb5/views` at b367ded (gate) and eecba57 (F1 fix); base `migration/scintilla` 523f907
- **Spec:** `docs/superpowers/specs/2026-11-28-scintilla-migration.md` §3.8.3, §3.8.5 (amended), §3.8.8, §5.4 A2, §10.3 SB5, §12
- **Result:** round 1 returned on F1 (material, guide text). Scoped re-check: F1 closed, **validated**. Builder score **9.30**.

## Round 1 (all checks run by the gate)

| Check | Result |
|---|---|
| Release / ASan ctest | 32 of 32 / 32 of 32; sanitizer grep 0 (stricter options on 5 suites: 0) |
| Removed-assertion grep | exactly A2 (`test_t3_2_save_ui:227`); no QSKIP or QEXPECT_FAIL added |
| Function length; sizes | OK; `mainwindow.cpp` 2404 → 2380, `mainwindow_extended.cpp` 1262 → 1240, new files ≤ 356 lines |
| `-functions` against a 523f907 base build (28 suites); inventories | identical; unchanged |
| Failing first | cd84598: 9 passed, 8 failed (including the function list finding no C++ symbols and the Select All +173 MB); 02adb45: the tab-cross case fails |
| Mutations (functionlist and markdownmode guards removed) | both caught |
| Live app (Xephyr) | minimap band, LargeView notice "shown whole, read-only", hover × and tooltip |
| Status bar Length | exact UTF-16 length (fixes the +1 seen in the SB4 run) |

Deviations, all accepted:
1. No plugin `onSelectionChanged` for LargeFile views (recorded in §3.8.7).
2. Length drops the +1.
3. The Validate Hadith U+2029 quirk is dropped (§12 allows it).
4. TabWidget forwards close requests itself.

## Findings

- **F1 (material, builder):** the `guide.html#multicursor` text claimed delete line, move line and toggle comment act at every cursor; they act on the main cursor only. Fixed in eecba57. The scoped re-check closed it against the source: `LineDelete` uses `MainCaret`; `MoveSelectedLines` uses the main range; toggle comment is a single-range transform; Duplicate, Backspace and paste (`SC_MULTIPASTE_EACH`) loop over every selection.
- **F2 (material, programme):** on X11, Select All copies the selection to PRIMARY: +174,872 KiB retained on 60 MiB under xcb, which the offscreen CTest cannot see (`ScintillaQt.cpp:408-421`). Routed to spec change SC7, a recorded patch capping PRIMARY at 16 MiB, under separate spec gate.
- **F3 (minor):** the plugin `onSelectionChanged` suppression is recorded in §3.8.7 and listed for the SB6 release notes.
- **O1 (observation):** the notification bar grows to about 400 px when a notice shows (pre-existing; `notificationbar.*` is outside SB5's files). Logged in §12 as a pre-1.1.0 small task.
