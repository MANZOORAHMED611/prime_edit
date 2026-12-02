// Editor side of the Notepad++-style transforms (spec 3.7.1 rows 25, 39-44).
// The transforms are pure functions (core/texttransforms.h); this file picks
// the text they read and writes the result back. textInRange and replaceRange
// are the only replacement point; positions are UTF-16.
#include "editor.h"
#include "core/document.h"
#include "core/utf8scan.h"
#include "syntax/lexercatalog.h"

#include <algorithm>

QString Editor::textInRange(int start, int end) const
{
    return Utf8Scan::toQString(bytesInRange(bytePos(start), bytePos(end)));
}

// One undo action. A user edit, not a synced one: the save point moves.
void Editor::replaceRange(int start, int end, const QString &text, bool selectResult)
{
    const sptr_t from = bytePos(start);
    const QByteArray utf8 = text.toUtf8();
    send(SCI_BEGINUNDOACTION);
    send(SCI_SETTARGETRANGE, from, bytePos(end));
    send(SCI_REPLACETARGET, utf8.size(), reinterpret_cast<sptr_t>(utf8.constData()));
    send(SCI_ENDUNDOACTION);
    const sptr_t after = from + utf8.size();
    setSelectionBytes(selectResult ? from : after, after);
}

// Each match is replaced where it is, back to front so earlier byte positions
// stay valid, inside one undo action. Only the matched text changes, so
// markers (bookmarks), folds, the caret and the scroll position on untouched
// text stay put, as in Notepad++. Matches are found in the whole text, so ^
// and lookbehind at a selection's edge see what surrounds it (as #39).
int Editor::replaceMatches(TransformScope scope, const MatchFinder &find)
{
    if (isReadOnly() || !find)
        return 0;
    const QPair<int, int> range = scopeRange(scope);
    if (scope == TransformScope::Selection && range.first == range.second)
        return 0;
    const QString text = rawText();
    // A column selection (or several carets): only what each row selects.
    // Scintilla moves those selections with the edits, so they stay.
    const bool perSelection = scope == TransformScope::Selection && send(SCI_GETSELECTIONS) > 1;
    const QVector<SearchEngine::Replacement> matches =
        perSelection ? matchesInSelections(text, find) : find(text, range.first, range.second);
    const QVector<QPair<sptr_t, sptr_t>> spans = byteSpans(text, matches);  // before any edit
    const sptr_t scopeStart = bytePos(range.first);
    const sptr_t scopeEnd = bytePos(range.second);
    const sptr_t lengthBefore = send(SCI_GETLENGTH);
    applyReplacements(text, matches, spans);
    if (scope == TransformScope::Selection && !perSelection)  // the selection still covers the scope
        setSelectionBytes(scopeStart, scopeEnd + send(SCI_GETLENGTH) - lengthBefore);
    return int(matches.size());
}

// The matches inside each selection, in document order. Selections never
// overlap, but two may touch, and both then see a zero-length match at their
// shared edge; it is kept once.
QVector<SearchEngine::Replacement> Editor::matchesInSelections(const QString &text, const MatchFinder &find) const
{
    QVector<SearchEngine::Replacement> matches;
    for (const QPair<int, int> &row : selectionRanges()) {
        for (const SearchEngine::Replacement &m : find(text, row.first, row.second)) {
            const bool repeat = !matches.isEmpty() && matches.constLast().start == m.start
                                && matches.constLast().length == m.length;
            if (!repeat)
                matches.append(m);
        }
    }
    return matches;
}

// Count, Mark All and Find All "In selection" search these, as Replace All
// does (matchesInSelections), so a column selection counts only its rows.
QVector<QPair<int, int>> Editor::selectionRanges() const
{
    QVector<QPair<int, int>> rows;
    for (sptr_t i = 0; i < send(SCI_GETSELECTIONS); ++i) {
        const QPair<int, int> row(utf16Pos(send(SCI_GETSELECTIONNSTART, i)), utf16Pos(send(SCI_GETSELECTIONNEND, i)));
        if (row.first < row.second)
            rows.append(row);
    }
    std::sort(rows.begin(), rows.end());
    return rows;
}

namespace {

// UTF-8 length of text[from, to): 1-3 bytes per BMP unit, 4 per pair.
sptr_t utf8Length(const QString &text, int from, int to)
{
    sptr_t bytes = 0;
    for (int i = from; i < to; ++i) {
        const char16_t u = text.at(i).unicode();
        if (u < 0x80)
            bytes += 1;
        else if (u < 0x800)
            bytes += 2;
        else if (QChar::isHighSurrogate(u) && i + 1 < to && QChar::isLowSurrogate(text.at(i + 1).unicode())) {
            bytes += 4;
            ++i;
        } else
            bytes += 3;
    }
    return bytes;
}

} // namespace

// Each match's byte range, in one pass over the text from the first match:
// bytePos walks from its line's start, so calling it per match was
// O(matches x line length) - minutes on a long minified line (gate B1). If
// the count disagrees with Scintilla at the end (bytes the UTF-16 view does
// not round-trip), every position is asked of Scintilla instead.
QVector<QPair<sptr_t, sptr_t>> Editor::byteSpans(const QString &text,
                                                 const QVector<SearchEngine::Replacement> &matches) const
{
    QVector<QPair<sptr_t, sptr_t>> spans;
    if (matches.isEmpty())
        return spans;
    spans.reserve(matches.size());
    int at = matches.first().start;
    sptr_t byte = bytePos(at);
    for (const SearchEngine::Replacement &m : matches) {
        byte += utf8Length(text, at, m.start);
        const sptr_t end = byte + utf8Length(text, m.start, m.start + m.length);
        spans.append({byte, end});
        at = m.start + m.length;
        byte = end;
    }
    if (byte == bytePos(at))
        return spans;
    for (int i = 0; i < matches.size(); ++i)
        spans[i] = {bytePos(matches.at(i).start), bytePos(matches.at(i).start + matches.at(i).length)};
    return spans;
}

// Back to front, so the byte ranges taken before the first edit stay valid.
// textChanged, the margin width and the undo state are updated once for the
// batch rather than twice per match (100k matches: edits ~430 -> ~250 ms).
void Editor::applyReplacements(const QString &text, const QVector<SearchEngine::Replacement> &matches,
                               const QVector<QPair<sptr_t, sptr_t>> &spans)
{
    bool changed = false;
    m_batchEdit = true;
    send(SCI_BEGINUNDOACTION);
    for (int i = int(matches.size()) - 1; i >= 0; --i) {
        const SearchEngine::Replacement &m = matches.at(i);
        if (QStringView(text).mid(m.start, m.length) == m.text)
            continue;  // nothing would change
        const QByteArray utf8 = m.text.toUtf8();
        send(SCI_SETTARGETRANGE, spans.at(i).first, spans.at(i).second);
        send(SCI_REPLACETARGET, utf8.size(), reinterpret_cast<sptr_t>(utf8.constData()));
        changed = true;
    }
    send(SCI_ENDUNDOACTION);
    m_batchEdit = false;
    if (!changed)
        return;
    updateMarginWidths();
    emit textChanged();
    notifyUndoState();
}

QPair<int, int> Editor::scopeRange(TransformScope scope) const
{
    const QPair<int, int> sel = selectionRange();
    const bool any = sel.first != sel.second;
    if (scope == TransformScope::Selection)
        return sel;
    const bool orDocument = scope == TransformScope::LinesOrDocument || scope == TransformScope::WholeLinesOrDocument;
    if (scope == TransformScope::Document || (!any && orDocument))
        return {0, textLength()};
    const int first = lineFromPosition(sel.first);
    int last = lineFromPosition(sel.second);
    // A selection that ends at column 0 of a later line does not include it,
    // as in Notepad++.
    if (any && last != first && sel.second == positionFromLine(last))
        --last;
    if (scope == TransformScope::WholeLinesOrDocument && last < lineCount())
        return {positionFromLine(first), positionFromLine(last + 1)};
    return {positionFromLine(first), positionFromLine(last) + lineLength(last)};
}

bool Editor::scopeEndsDocument(TransformScope scope) const
{
    return scopeRange(scope).second == textLength();
}

// Notepad++ Insert Blank Line Above/Below Current: an empty line with no
// indentation, and the caret on it.
void Editor::insertBlankLine(bool above)
{
    if (isReadOnly())
        return;
    const int line = currentLine();
    const int at = above ? positionFromLine(line) : positionFromLine(line) + lineLength(line);
    replaceRange(at, at, QStringLiteral("\n"), false);
    setCursorPosition(above ? at : at + 1);
}

// Notepad++ Select and Find Next: with nothing selected, the word under the
// caret becomes the selection.
QString Editor::selectWordIfNoSelection()
{
    if (send(SCI_GETSELECTIONEMPTY)) {
        const sptr_t caret = caretPos();
        setSelectionBytes(send(SCI_WORDSTARTPOSITION, caret, 1), send(SCI_WORDENDPOSITION, caret, 1));
    }
    const QPair<int, int> sel = selectionRange();
    return textInRange(sel.first, sel.second);
}

// Selects from the brace at (or before) the caret to its match, both included.
bool Editor::selectBetweenMatchingBraces()
{
    const TextTransforms::BracePair pair = TextTransforms::matchingBrace(rawText(), cursorPosition());
    if (!pair.isValid())
        return false;
    select(qMin(pair.brace, pair.match), qMax(pair.brace, pair.match) + 1);
    return true;
}

// Command-line navigation (-n -c -p). A column past the end of the line stops
// at its end; a line or position past the document is ignored.
void Editor::goToLineColumn(int line, int column)
{
    if (line < 1 || line > lineCount())
        return;
    const int pos = positionFromLine(line) + qBound(0, column - 1, lineLength(line));
    send(SCI_ENSUREVISIBLEENFORCEPOLICY, line - 1);
    setCursorPosition(pos);
    send(SCI_VERTICALCENTRECARET);
}

void Editor::goToPosition(int position)
{
    if (position < 0 || position > textLength())
        return;
    const sptr_t pos = bytePos(position);
    send(SCI_ENSUREVISIBLEENFORCEPOLICY, send(SCI_LINEFROMPOSITION, pos));
    setSelectionBytes(pos, pos);
    send(SCI_VERTICALCENTRECARET);
}

TextTransforms::CommentSyntax Editor::commentSyntax() const
{
    return LexerCatalog::commentSyntax(language());
}

bool Editor::applyTextTransform(TransformScope scope, const TextTransform &fn)
{
    if (isReadOnly() || !fn)
        return false;
    const QPair<int, int> range = scopeRange(scope);
    if (scope == TransformScope::Selection && range.first == range.second)
        return false;
    const QString before = textInRange(range.first, range.second);
    const QString after = fn(before);
    if (after == before)
        return false;
    const bool hadSelection = hasSelection();
    const int caret = cursorPosition();
    replaceRange(range.first, range.second, after, hadSelection);
    if (!hadSelection)
        setCursorPosition(qMin(caret, textLength()));  // the caret stays put
    return true;
}
