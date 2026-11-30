# Output gate — the C/C++ language server starts only inside a project

- **Date:** 2026-11-29
- **Owner decision:** Mohammed, 2026-11-29
- **Gate agent:** Umar
- **Builder:** uthman
- **Branch:** `feat/lsp-needs-project` (2f92018, bcbba8b; F1 fix 2fba279)
- **Result: validated.** Builder score 9.6.

## Checks (run by the gate)

| Check | Result |
|---|---|
| clangd 14 lookup | `strings` lists `compile_commands.json`, `build/compile_commands.json` and `compile_flags.txt` (no `build/compile_flags.txt`). `clangd --check` on 9 fixtures plus an LSP-mode symlink probe all agree with `insideProject()`. |
| Failing first, then green | 16 passed / 2 failed at 2f92018, then 18 / 0 at head; full Release 34 of 34 |
| Mutations | always-true caught; no parent walk caught; `isFile` → `exists` survived (fixed by F1, now caught); the empty-path guard can't be reached by a language that has a server |
| Test rule 2 | existing cases only gain a `compile_flags.txt` fixture line. They are not vacuous: without that line, both fail. |
| Strict ASan | 34 of 34; sanitizer grep 0 |
| Live run, offscreen, real clangd | loose file: no server, no diagnostics. Project file: 2 real diagnostics. Directory-named marker: no server. Symlinked folder: server starts. `.py`: unaffected. |
| Cost per file open | about 140 µs worst case |

## Findings

- **F1 (minor):** a directory named like a marker was untested. A row was added in 2fba279; it fails under the `isFile` → `exists` mutation and passes at head.
- **F2 (minor, follow-up):** a loose C/C++ file opened while a project's clangd is running still sends requests, didSave and didClose without a didOpen. clangd rejects them and shows no diagnostics. Logged in spec §12.
- **F3 (minor):** the spec §12 wording now matches what shipped: C/C++ only, three markers (e6c7b0d).
