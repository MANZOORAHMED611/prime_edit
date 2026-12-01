// The Scintilla lexer behind the JSON-rule languages (spec 3.6). Implements
// ILexer5 directly rather than on Lexilla's DefaultLexer: lexlib's headers are
// private to the vendored lexilla target, and the build glue is not this
// task's to change. Nothing DefaultLexer adds (word lists, sub-styles) is used.
#include "syntax/jsonrulelexer.h"

#include "syntax/jsonrules.h"
#include "core/utf8scan.h"
#include "ui/editorids.h"

#include <ILexer.h>
#include <SciLexer.h>
#include <Scintilla.h>

#include <algorithm>
#include <string>

using namespace EditorIds;

namespace {

constexpr int kInCommentState = 1;
constexpr int kMaxIndentLevel = SC_FOLDLEVELNUMBERMASK - SC_FOLDLEVELBASE;

const char *const kStyleNames[] = {"default", "keyword", "type", "function", "string", "number",
                                   "comment", "preprocessor", "operator", "tag", "attribute", "variable"};

// The languages the old editor folded by indentation (editor.cpp:1826-1831 at
// ce5d206); every other definition folds by braces.
bool foldsByIndent(const QString &definition)
{
    static const QStringList indented = {"python", "yaml", "coffeescript", "nim", "haskell"};
    return indented.contains(definition);
}

// Spreads one style per UTF-16 unit over the line's UTF-8 bytes. False when
// the byte counts disagree (bytes that were not valid UTF-8).
bool toByteStyles(const QString &line, const QByteArray &unitStyles, size_t byteLength, std::string &out)
{
    out.clear();
    for (int i = 0; i < line.size(); ++i) {
        const char16_t c = line.at(i).unicode();
        const bool pair = QChar::isHighSurrogate(c) && i + 1 < line.size() && QChar::isLowSurrogate(line.at(i + 1).unicode());
        out.append(pair ? 4 : c < 0x80 ? 1 : c < 0x800 ? 2 : 3, unitStyles[i]);
        if (pair)
            ++i;
    }
    return out.size() == byteLength;
}

std::string lineBytes(Scintilla::IDocument *doc, Sci_Position line)
{
    const Sci_Position start = doc->LineStart(line);
    std::string bytes(size_t(doc->LineEnd(line) - start), '\0');
    doc->GetCharRange(bytes.data(), start, Sci_Position(bytes.size()));
    return bytes;
}

bool isBlank(Scintilla::IDocument *doc, Sci_Position line)
{
    const std::string bytes = lineBytes(doc, line);
    return bytes.find_first_not_of(" \t") == std::string::npos;
}

int indentLevel(Scintilla::IDocument *doc, Sci_Position line)
{
    return SC_FOLDLEVELBASE + std::min(doc->GetLineIndentation(line), kMaxIndentLevel);
}

class RuleLexer final : public Scintilla::ILexer5
{
public:
    explicit RuleLexer(const QString &definition) : m_indentFold(foldsByIndent(definition)) {}
    bool load(const QString &definition) { return m_rules.load(definition); }

    int SCI_METHOD Version() const override { return Scintilla::lvRelease5; }
    void SCI_METHOD Release() override { delete this; }
    const char *SCI_METHOD PropertyNames() override { return "fold"; }
    int SCI_METHOD PropertyType(const char *) override { return SC_TYPE_BOOLEAN; }
    const char *SCI_METHOD DescribeProperty(const char *) override { return ""; }
    Sci_Position SCI_METHOD PropertySet(const char *key, const char *val) override;
    const char *SCI_METHOD DescribeWordListSets() override { return ""; }
    Sci_Position SCI_METHOD WordListSet(int, const char *) override { return -1; }
    void SCI_METHOD Lex(Sci_PositionU startPos, Sci_Position length, int, Scintilla::IDocument *doc) override;
    void SCI_METHOD Fold(Sci_PositionU startPos, Sci_Position length, int, Scintilla::IDocument *doc) override;
    void *SCI_METHOD PrivateCall(int, void *) override { return nullptr; }
    int SCI_METHOD LineEndTypesSupported() override { return SC_LINE_END_TYPE_DEFAULT; }
    int SCI_METHOD AllocateSubStyles(int, int) override { return -1; }
    int SCI_METHOD SubStylesStart(int) override { return -1; }
    int SCI_METHOD SubStylesLength(int) override { return 0; }
    int SCI_METHOD StyleFromSubStyle(int subStyle) override { return subStyle; }
    int SCI_METHOD PrimaryStyleFromStyle(int style) override { return style; }
    void SCI_METHOD FreeSubStyles() override {}
    void SCI_METHOD SetIdentifiers(int, const char *) override {}
    int SCI_METHOD DistanceToSecondaryStyles() override { return 0; }
    const char *SCI_METHOD GetSubStyleBases() override { return ""; }
    int SCI_METHOD NamedStyles() override { return int(std::size(kStyleNames)); }
    const char *SCI_METHOD NameOfStyle(int style) override;
    const char *SCI_METHOD TagsOfStyle(int) override { return ""; }
    const char *SCI_METHOD DescriptionOfStyle(int) override { return ""; }
    const char *SCI_METHOD GetName() override { return JsonRuleLexer::kName; }
    int SCI_METHOD GetIdentifier() override { return SCLEX_AUTOMATIC; }
    const char *SCI_METHOD PropertyGet(const char *key) override;

private:
    bool lexLine(Scintilla::IDocument *doc, Sci_Position line, bool inComment);
    int braceLevelAfter(Scintilla::IDocument *doc, Sci_Position line, int level) const;
    void foldBraces(Scintilla::IDocument *doc, Sci_Position first, Sci_Position last) const;
    void foldIndent(Scintilla::IDocument *doc, Sci_Position first, Sci_Position last) const;

    JsonRules m_rules;
    bool m_indentFold;
    bool m_fold = false;
    std::string m_styles;
};

Sci_Position RuleLexer::PropertySet(const char *key, const char *val)
{
    if (std::string(key) != "fold")
        return -1;
    const bool fold = std::string(val) == "1";
    if (fold == m_fold)
        return -1;
    m_fold = fold;
    return 0;  // refold from the start
}

const char *RuleLexer::PropertyGet(const char *key)
{
    return std::string(key) == "fold" ? (m_fold ? "1" : "0") : "";
}

const char *RuleLexer::NameOfStyle(int style)
{
    return style >= 0 && style < NamedStyles() ? kStyleNames[style] : "";
}

void RuleLexer::Lex(Sci_PositionU startPos, Sci_Position length, int, Scintilla::IDocument *doc)
{
    if (length <= 0)
        return;
    Sci_Position line = doc->LineFromPosition(Sci_Position(startPos));
    const Sci_Position last = doc->LineFromPosition(Sci_Position(startPos) + length - 1);
    bool inComment = line > 0 && (doc->GetLineState(line - 1) & kInCommentState);
    doc->StartStyling(doc->LineStart(line));
    for (; line <= last; ++line)
        inComment = lexLine(doc, line, inComment);
}

// Styles one line and its line break; returns whether the next line starts
// inside a block comment (kept in the line state, read by the next Lex).
bool RuleLexer::lexLine(Scintilla::IDocument *doc, Sci_Position line, bool inComment)
{
    const std::string bytes = lineBytes(doc, line);
    const QString text = Utf8Scan::toQString(bytes.data(), qint64(bytes.size()));
    bool endsInComment = false;
    const QByteArray units = m_rules.styleLine(text, inComment, &endsInComment);
    if (!toByteStyles(text, units, bytes.size(), m_styles))
        m_styles.assign(bytes.size(), char(STYLE_JSON_DEFAULT));
    doc->SetStyles(Sci_Position(m_styles.size()), m_styles.data());
    const Sci_Position breakLength = doc->LineStart(line + 1) - doc->LineEnd(line);
    if (breakLength > 0)
        doc->SetStyleFor(breakLength, char(endsInComment ? STYLE_JSON_COMMENT : STYLE_JSON_DEFAULT));
    doc->SetLineState(line, endsInComment ? kInCommentState : 0);
    return endsInComment;
}

void RuleLexer::Fold(Sci_PositionU startPos, Sci_Position length, int, Scintilla::IDocument *doc)
{
    if (!m_fold || length <= 0)
        return;
    const Sci_Position first = doc->LineFromPosition(Sci_Position(startPos));
    const Sci_Position last = doc->LineFromPosition(Sci_Position(startPos) + length - 1);
    if (m_indentFold)
        foldIndent(doc, first, last);
    else
        foldBraces(doc, first, last);
}

// Brace depth after the line; braces inside strings and comments do not count.
int RuleLexer::braceLevelAfter(Scintilla::IDocument *doc, Sci_Position line, int level) const
{
    const Sci_Position start = doc->LineStart(line);
    const std::string bytes = lineBytes(doc, line);
    for (size_t i = 0; i < bytes.size(); ++i) {
        if (bytes[i] != '{' && bytes[i] != '}')
            continue;
        const int style = doc->StyleAt(start + Sci_Position(i));
        if (style == STYLE_JSON_STRING || style == STYLE_JSON_COMMENT)
            continue;
        level += bytes[i] == '{' ? 1 : -1;
    }
    return std::clamp(level, SC_FOLDLEVELBASE, int(SC_FOLDLEVELNUMBERMASK));
}

// A line's level is the depth at its start, so the closing brace stays in
// the fold, as the old findFoldEnd hid it. The level after the line is kept
// in the upper 16 bits, the Lexilla convention, for the next call to start from.
void RuleLexer::foldBraces(Scintilla::IDocument *doc, Sci_Position first, Sci_Position last) const
{
    int level = first > 0 ? doc->GetLevel(first - 1) >> 16 : SC_FOLDLEVELBASE;
    level = std::max(level, int(SC_FOLDLEVELBASE));
    for (Sci_Position line = first; line <= last; ++line) {
        const int next = braceLevelAfter(doc, line, level);
        const int header = next > level ? SC_FOLDLEVELHEADERFLAG : 0;
        doc->SetLevel(line, level | header | (next << 16));
        level = next;
    }
}

// The old indentation rule: a line heads a fold when the next non-blank line
// is indented more. Blank lines take the next non-blank line's level, so the
// blank lines before a dedent stay outside the fold.
void RuleLexer::foldIndent(Scintilla::IDocument *doc, Sci_Position first, Sci_Position last) const
{
    // Scintilla refolds from the edited line, but that line's indent decides
    // whether the line above heads a fold: start from the previous non-blank
    // line, as LexPython does.
    if (first > 0)
        --first;
    while (first > 0 && isBlank(doc, first))
        --first;
    const Sci_Position lastLine = doc->LineFromPosition(doc->Length());
    Sci_Position next = first;
    for (Sci_Position line = first; line <= last; ++line) {
        if (next <= line) {
            next = line + 1;
            while (next <= lastLine && isBlank(doc, next))
                ++next;
        }
        const int nextLevel = next <= lastLine ? indentLevel(doc, next) : SC_FOLDLEVELBASE;
        if (isBlank(doc, line)) {
            doc->SetLevel(line, nextLevel | SC_FOLDLEVELWHITEFLAG);
            continue;
        }
        const int own = indentLevel(doc, line);
        doc->SetLevel(line, own | (nextLevel > own ? SC_FOLDLEVELHEADERFLAG : 0));
    }
}

} // namespace

namespace JsonRuleLexer {

Scintilla::ILexer5 *create(const QString &definition)
{
    auto *lexer = new RuleLexer(definition);
    if (!lexer->load(definition)) {
        delete lexer;
        return nullptr;
    }
    return lexer;
}

} // namespace JsonRuleLexer
