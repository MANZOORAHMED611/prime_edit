#ifndef LEXERCATALOG_H
#define LEXERCATALOG_H

#include <QString>

#include "core/document.h"
#include "core/texttransforms.h"

class ScintillaEditBase;

// Language -> Lexilla lexer (spec 2026-11-28-scintilla-migration.md, 3.6).
// SB2 holds the lexer names, fold=1 and the comment delimiters; SB3 adds the
// keyword sets, the JSON-rule lexer for the 19 languages Lexilla lacks, and
// the theme styles. A language is resolved the way SyntaxHighlighter resolved
// it: an id ("cpp"), a display name ("C++") or a common alias ("py").
namespace LexerCatalog {

// The resources/syntax/<name>.json definition the language resolves to, or
// an empty string when there is none (plain text).
QString definitionName(const QString &language);

// The Lexilla lexer for the language; empty for plain text and for the
// languages that stay on their JSON rules.
QString lexerName(const QString &language);

// The definition's comment delimiters; empty for plain text.
TextTransforms::CommentSyntax commentSyntax(const QString &language);

// Sets the document's lexer and its properties through the view (the lexer
// belongs to the Scintilla document, so every view of it shares the styling).
// Medium and Large documents have no style bytes and get no lexer.
void apply(ScintillaEditBase *view, const QString &language, Document::FileMode mode);

} // namespace LexerCatalog

#endif // LEXERCATALOG_H
