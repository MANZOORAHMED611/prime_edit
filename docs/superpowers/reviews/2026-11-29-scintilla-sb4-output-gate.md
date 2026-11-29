# Output gate — SB4 (LSP incremental sync)

- **Date:** 2026-11-29
- **Gate agent:** Umar (did not author the work)
- **Builder:** uthman
- **Branch:** `sb4/lsp` at 724c347, base b82e9a6
- **Spec:** `docs/superpowers/specs/2026-11-28-scintilla-migration.md` §3.8.1, §3.8.8, §4.1, §10.3 SB4
- **Result:** round 1 returned solely because DoD 3 (manual clangd receipt) was unverified: clangd was not installed. Mohammed installed clangd 14. Scoped re-check of DoD 3: **validated.** Builder score **8.31** (accuracy 7, completeness 10, constraint adherence 8, cross-agent consistency 8, autonomy 10).

## Round 1 (all checks run by the gate)

| Check | Result |
|---|---|
| Release / ASan ctest | 30 of 30 / 30 of 30; sanitizer grep 0, including the fake-server child processes (`log_path`) |
| Function length; file sizes | OK; `lspclient.cpp` 498 lines |
| Assertion greps; `-functions` (26 suites); inventories | empty; identical; unchanged |
| Failing first at b113ef5 | 8 of 8 cases fail; the implementation commit touches `src/` only |
| Gate's own mutations (6) | each caught: no pre-request flush, byte columns, no reload resync, active-only flush, LargeFile accepted |
| Live app run, fake server | versions 2–8, 77 ranged changes, 0 full; server copy equals the saved file; emoji delete is a UTF-16 range |
| Response-handler refactor | behaviour identical to base (hover, definition, completion, references) |

## DoD 3 re-check (clangd 14.0.0, build-tree app, scratch profile, Xephyr)

- didOpen v1, then didChange v2–v13 with no gaps: 12 messages, 95 changes, every one ranged, none full-text. Sync kind incremental; positions UTF-16 (default).
- The edits include Arabic comments, ✓, 😀 and 😀🎉 placed before an identifier.
- publishDiagnostics is empty for v1–v12, so clangd's copy matched the editor. At v13 the deliberate `bogus_id` error is reported at 13:12–20 (UTF-16), exactly under the identifier. This proves clangd's buffer equals the replayed text.
- Go to Definition: the request at 13:27 (UTF-16) is answered with line 6, `int add_numbers`; the status bar shows `Ln : 7  Col : 1`.
- Evidence: `scratchpad/sb4/clangd-run/clangd-receipt.log`, screenshots 05–07; gate replay script `scratchpad/umar_replay.py`.

## Findings

- **F1 (minor):** §4.1 said the tracker is consumed by LSPBridge; it is consumed by LSPClient. Spec fixed in 8aed04b.
- **F2 (minor, declared):** a reload that turns a LargeFile document editable does not reopen it on the language server; a Save As URI change is unhandled (pre-existing). Logged in spec §12 as post-1.1.0 follow-ups.
- **F3 (minor):** if Move to Other View ever creates a new Editor, it must call `onEditorOpened`. Not triggered: SB5 keeps reparenting (spec §3.8.5 amended).
- **F4 (minor):** two entries added to the top-level CMake source list. Ratified by the orchestrator.
- **Receipt corrections (DoD 3 wording):** the didChange versions run 2→13, not 2→14. The UTF-8 byte column at the caret is 31, not 29. There is one `E[` line, the session-end transport EOF after quit; it is not a sync error.

## Deviations (rulings)

All accepted:
1. Trackers live in LSPClient.
2. The test is split into `.h` and `_server.cpp`.
3. Behaviour changes: didOpen records version 1; didClose is sent on Document destruction; no didChange is sent when sync is None.
4. Helper refactor; the dead `referencesResult` connection is removed.
5. Two items not done (F2) become follow-ups.

## Observed in the clangd run, outside SB4 (routed separately)

- A line holding only `// تعليق بالعربية ✓` draws blank. This is a bug, not R1; a fix workstream was dispatched.
- 🎉 draws as a missing-glyph box.
