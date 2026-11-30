# Output gate — SB3 (highlighting and themes)

- **Date:** 2026-11-29
- **Gate agent:** Umar (did not author the work)
- **Builder:** ali
- **Branch:** `sb3/highlight` at b33bb11 (gate), base `migration/scintilla` b82e9a6
- **Spec:** `docs/superpowers/specs/2026-11-28-scintilla-migration.md` §3.6, §4.4, §10.3 SB3, §12
- **Result:** returned on one material item (G-1, missing evidence only, no code change). **Validated** once the orchestrator transcribed the handover text below. Builder score 8.30, rising to about 9.3 with G-1 closed.

## Owner decisions in scope (Mohammed, 2026-11-29)

1. **`editor.cpp` `applyLook()` seam:** now calls `ThemeStyleMap::apply`; `MARK_CURRENT_LINE` moved into `editorids.h`.
2. **`crash_test.cpp:45`:** the unused highlighter include is removed; `highlighter.*` is deleted.
3. **`theme.cpp` colour values:**
   - Default Light and Default Dark get the modern palette.
   - **Notepad++ stays the default theme.** Its syntax and selection colours are unchanged; only the chrome is softened (caret line `#e8e8ff` → `#f1f4f9`, gutter, fold and bookmark margins, indent guides, whitespace).

## Verification (run by the gate)

| Check | Result |
|---|---|
| File scope (`b82e9a6..b33bb11`) | 21 files, all within SB3 ownership or the approved extensions |
| Release build / ctest | 0 warnings / 30 of 30 |
| ASan/UBSan, strict, `ctest -V` | 30 of 30; sanitizer grep 0; `test_s2_highlight` 21 of 21 |
| Failing first at ee80441 | 19 of 21 cases fail |
| Function length; largest file | OK; 400 lines |
| Assertion greps; `-functions` (25 suites + tst_markdown); inventories | empty; identical; unchanged |
| Catalog vs §3.6 | 77 Lexilla + 19 JSON-rule entries, matching; style tables for all 47 distinct lexers |
| Performance on 10 MB files vs base | scroll paint level with base; first paint within tens of ms |
| Medium (30 MiB) and LargeFile (60 MiB) documents | no lexer (`endStyled=0`) |
| JSON-rule byte mapping (Arabic, emoji, multi-line block comment) | correct |
| Arabic fallback | substitution honoured (Liberation Mono control pair, HEAD vs base) |
| §12 caret-line toggle | fixed via `SCI_SETELEMENTCOLOUR`; tests pass |

## Findings

- **G-1 (material, evidence only):** DoD item 4, the `#themes` text for SB5, was not in the evidence Umar received. The builder's receipt had it; it is transcribed below, and the SB5 brief carries it. **Closed.**
- **G-2 (minor):** `JsonRuleLexer::foldIndent` does not step back a line on edits, so indenting line N does not make line N−1 a fold header on the paint path. This cannot happen in the app today, because every indent-folding language uses a Lexilla lexer. Sent to the builder as a note; fixed in 54c0c7c (test deeefc5 failing first; the orchestrator reviewed the diff).
- **G-3 (minor):** `MARK_CURRENT_LINE` (4) was missing from the spec §4.4 table. Fixed by the orchestrator in aaaf280.
- **G-4 (minor):** the css and html representative rows pass whatever keyword lists are set. The builder chose to drop the claim: a comment in deeefc5 says those rows check only the keyword class colour. No assertion changed.
- **G-5 (info, for SB6):** whole-file JSON-rule lexing costs about 2.0 s per 10 MB. Measure Ctrl+End on a 20 MiB JSON-rule file in SB6.

Declared deviations: all accepted. They are: JsonRuleLexer implements `ILexer5` directly; style tables live in `themestyletables.cpp`; keyword lists are lowercased; HTML-family keyword sets are mapped into the hypertext lexer's own sets; markdown headers use eolfill; four JSON-rule port differences; fold and bookmark accent colours; five corrected expectations in the builder's own new suite.

## `#themes` handover text for SB5 (from the builder's receipt)

> **Themes.** Open Settings > Preferences > Appearance and pick a theme; it applies at once to every open editor: syntax colours, gutter, fold marks, selection and the current-line band. Available: Notepad++ (default), Default Light, Default Dark, Olive, Monokai, Dracula, Nord, Solarized Light, Solarized Dark. Custom themes are JSON files imported through the Theme Editor. Notepad++ keeps its familiar syntax colours, with a softer gutter and current-line band.
>
> **Syntax highlighting.** 96 languages. 77 use Lexilla lexers (the lexers Notepad++ uses); 19 use PrimeEdit's rule files: Awk, Crystal, CSV, Dockerfile, Elixir, Fish, Git, GraphQL, HCL, Jsonnet, Meson, Nginx, Pkl, Prolog, reStructuredText, Sass, Terraform, Vim, WebAssembly. Keywords are bold, comments italic, tags take the keyword colour, and attributes, preprocessor lines and variables take the variable colour. Files opened in the large-file modes are shown without highlighting.
>
> **Current line.** With Settings > Preferences > Editor > "Highlight current line" on, the caret's line gets a background band and its line number is marked in the gutter; turning it off removes both immediately.
>
> **Arabic and other scripts.** Characters the editor font lacks fall back, in order, to DejaVu Sans Mono, Liberation Mono, Courier New, Noto Sans Arabic, Amiri. Known limitation: a line mixing right-to-left and left-to-right text can draw overlapping glyphs (spec §3.7.2 R1, accepted by the owner).

Note: `resources/themes/*.json` is not loaded by the app; the live theme values are in `src/ui/theme.cpp`.
