#ifndef THEMESTYLETABLES_H
#define THEMESTYLETABLES_H

#include <cstddef>

// Per-lexer style tables for ThemeStyleMap (spec 3.6): which semantic class
// (EditorIds::STYLE_JSON_*, or one of the two text classes below) each
// Lexilla style id is painted with. Styles not listed keep STYLE_DEFAULT.
namespace ThemeStyleTables {

// Markdown emphasis: the default colour, bold or italic, as the old
// highlighter's bold and italic patterns drew it.
constexpr int CLASS_STRONG = 100;
constexpr int CLASS_EMPHASIS = 101;

struct StyleClass {
    int style;
    int semanticClass;
};

struct LexerTable {
    const char *lexer;
    const StyleClass *entries;
    size_t count;
};

// The table for a Lexilla lexer name, or null when it has none.
const LexerTable *forLexer(const char *lexerName);

} // namespace ThemeStyleTables

#endif // THEMESTYLETABLES_H
