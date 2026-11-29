#ifndef THEMESTYLEMAP_H
#define THEMESTYLEMAP_H

class QFont;
class ScintillaEditBase;
struct Theme;

// Theme -> Scintilla styles, elements, markers and indicators, per view (spec
// 2026-11-28-scintilla-migration.md, 3.6). Replaces SyntaxHighlighter's
// formats: each lexer's style ids are painted with the 11 semantic classes
// (keyword bold, comment italic), and the editor chrome takes the matching
// Theme fields. Called on every theme, font and language change.
namespace ThemeStyleMap {

// STYLE_DEFAULT takes the theme colours and the font, then every style is
// reset to it and the current lexer's styles are coloured. The caret-line
// band and the current line's number in the gutter follow
// Settings::highlightCurrentLine from then on, without another call.
// Registers the Arabic fallback fonts as substitutions of the font's family.
void apply(ScintillaEditBase *view, const Theme &theme, const QFont &font);

} // namespace ThemeStyleMap

#endif // THEMESTYLEMAP_H
