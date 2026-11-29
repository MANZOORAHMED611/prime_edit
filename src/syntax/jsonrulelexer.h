#ifndef JSONRULELEXER_H
#define JSONRULELEXER_H

#include <QString>

namespace Scintilla {
class ILexer5;
}

// The Scintilla lexer for the languages Lexilla has no lexer for (spec
// 2026-11-28-scintilla-migration.md, 3.6). It drives the resources/syntax
// JSON rules the old QSyntaxHighlighter used, styling with the 11 semantic
// classes of EditorIds (STYLE_JSON_*), and folds by indentation for the
// python family and by braces otherwise.
namespace JsonRuleLexer {

// The name the lexer reports (SCI_GETLEXERLANGUAGE).
inline constexpr char kName[] = "primeedit-json-rules";

// A new lexer for resources/syntax/<definition>.json, owned by the caller
// until handed to SCI_SETILEXER. Null when the definition does not exist.
Scintilla::ILexer5 *create(const QString &definition);

} // namespace JsonRuleLexer

#endif // JSONRULELEXER_H
