// Find, replace, Mark All, multi-selection, brace match, diagnostics and the
// whitespace view (spec 3.7.1 rows 11, 12, 14, 16, 18, 26, 28). Every match
// that lands in folded text is revealed before it is selected or replaced.
#include "editor.h"
#include "editorids.h"
#include "core/document.h"

#include <algorithm>

using namespace EditorIds;

// Whole word uses Scintilla's word characters (alphanumerics, '_', bytes
// >= 0x80), a small difference from Qt's Unicode boundaries (row 11).
void Editor::setFindFlags(QTextDocument::FindFlags flags)
{
    int sci = 0;
    if (flags & QTextDocument::FindCaseSensitively) sci |= SCFIND_MATCHCASE;
    if (flags & QTextDocument::FindWholeWords) sci |= SCFIND_WHOLEWORD;
    send(SCI_SETSEARCHFLAGS, sci);
}

// from > to searches backward.
bool Editor::searchTarget(const QByteArray &needle, sptr_t from, sptr_t to)
{
    send(SCI_SETTARGETRANGE, from, to);
    return send(SCI_SEARCHINTARGET, needle.size(), reinterpret_cast<sptr_t>(needle.constData())) >= 0;
}

void Editor::selectFound()
{
    const sptr_t start = send(SCI_GETTARGETSTART);
    const sptr_t end = send(SCI_GETTARGETEND);
    revealRange(start, end);
    send(SCI_SETSEL, start, end);
    send(SCI_SCROLLRANGE, start, end);
    notifyCaret();
}

// A forward search restarts at 0, a backward one at the end (row 11).
bool Editor::findNext(const QString &text, QTextDocument::FindFlags flags)
{
    if (text.isEmpty())
        return false;
    SearchEngine::Options opts;
    opts.caseSensitive = flags & QTextDocument::FindCaseSensitively;
    opts.wholeWord = flags & QTextDocument::FindWholeWords;
    opts.searchBackward = flags & QTextDocument::FindBackward;
    return findLiteral(text, opts, -1);
}

// Regular expressions and whole word go through SearchEngine, as Count, Mark
// and Replace All do, so every search action agrees on what matches and on
// what a word is; other Normal and Extended text is searched by Scintilla,
// which needs no copy of a large document.
bool Editor::findWithOptions(const QString &pattern, const SearchEngine::Options &opts, int from)
{
    if (pattern.isEmpty())
        return false;
    if (opts.mode == SearchEngine::Regex || opts.wholeWord)
        return findRegex(pattern, opts, from);
    const QString text = opts.mode == SearchEngine::Extended ? SearchEngine::expandEscapes(pattern) : pattern;
    return !text.isEmpty() && findLiteral(text, opts, from);
}

bool Editor::findLiteral(const QString &text, const SearchEngine::Options &opts, int from)
{
    const QByteArray needle = text.toUtf8();
    const sptr_t length = send(SCI_GETLENGTH);
    send(SCI_SETSEARCHFLAGS, (opts.caseSensitive ? SCFIND_MATCHCASE : 0) | (opts.wholeWord ? SCFIND_WHOLEWORD : 0));
    const bool backward = opts.searchBackward;
    const sptr_t start = from >= 0 ? bytePos(from) : send(backward ? SCI_GETSELECTIONSTART : SCI_GETSELECTIONEND);
    bool found = backward ? searchTarget(needle, start, 0) : searchTarget(needle, start, length);
    if (!found && opts.wrapAround)
        found = backward ? searchTarget(needle, length, 0) : searchTarget(needle, 0, length);
    if (found)
        selectFound();
    return found;
}

namespace {

// The next match after the empty one at `at`. A \r\n and a surrogate pair
// are each one step: between their halves PCRE2 would find the same empty
// match ($) again. At the end of the text the search wraps to the start,
// or finds nothing without Wrap around.
SearchEngine::Match matchAfterEmpty(const SearchEngine &engine, const QString &text, int at,
                                    const QString &pattern, const SearchEngine::Options &opts)
{
    if (at >= text.size())
        return opts.wrapAround ? engine.findMatch(text, 0, pattern, opts) : SearchEngine::Match{};
    const QStringView next = QStringView(text).mid(at, 2);
    const bool pair = next == u"\r\n" || (next.size() == 2 && next.at(0).isHighSurrogate());
    return engine.findMatch(text, at + (pair ? 2 : 1), pattern, opts);
}

} // namespace

bool Editor::findRegex(const QString &pattern, const SearchEngine::Options &opts, int from)
{
    const QString text = rawText();
    const QPair<int, int> sel = selectionRange();
    const int start = from >= 0 ? from : (opts.searchBackward ? sel.first : sel.second);
    SearchEngine engine;
    SearchEngine::Match match = engine.findMatch(text, start, pattern, opts);
    // An empty match at the caret is the one found last time (^$ on an empty
    // line): continue past it instead of finding it again.
    const bool again = match.start == start && match.length == 0 && sel.first == sel.second;
    if (again && from < 0 && !opts.searchBackward)
        match = matchAfterEmpty(engine, text, start, pattern, opts);
    if (match.start < 0)
        return false;
    send(SCI_SETTARGETRANGE, bytePos(match.start), bytePos(match.start + match.length));
    selectFound();
    return true;
}

bool Editor::findPrevious(const QString &text, QTextDocument::FindFlags flags)
{
    return findNext(text, flags | QTextDocument::FindBackward);
}

// One undo action; each match is revealed before it is replaced.
int Editor::replaceAll(const QString &findText, const QString &replaceText, QTextDocument::FindFlags flags)
{
    if (findText.isEmpty() || isReadOnly())
        return 0;
    const QByteArray needle = findText.toUtf8();
    const QByteArray with = replaceText.toUtf8();
    setFindFlags(flags);
    int count = 0;
    sptr_t from = 0;
    send(SCI_BEGINUNDOACTION);
    while (searchTarget(needle, from, send(SCI_GETLENGTH))) {
        revealRange(send(SCI_GETTARGETSTART), send(SCI_GETTARGETEND));
        send(SCI_REPLACETARGET, with.size(), reinterpret_cast<sptr_t>(with.constData()));
        from = send(SCI_GETTARGETEND);
        ++count;
        if (needle.isEmpty())
            break;
    }
    send(SCI_ENDUNDOACTION);
    notifyCaret();
    return count;
}

QSet<int> Editor::markAll(const QString &pattern, const SearchEngine::Options &opts, int from, int to)
{
    return markAll(pattern, opts, {qMakePair(from, to < 0 ? textLength() : to)});
}

QSet<int> Editor::markAll(const QString &pattern, const SearchEngine::Options &opts,
                          const QVector<QPair<int, int>> &ranges)
{
    clearMarks();
    QSet<int> lines;
    if (pattern.isEmpty())
        return lines;
    SearchEngine engine;
    const QVector<SearchResult> results = engine.findAll(rawText(), pattern, opts);
    send(SCI_SETINDICATORCURRENT, IND_FIND_MARK);
    for (const SearchResult &r : results) {
        if (r.line < 1 || r.line > lineCount())
            continue;
        const int start = positionFromLine(r.line) + r.column;
        if (!rangesContain(ranges, start, start + r.length))
            continue;
        const sptr_t b = bytePos(start);
        send(SCI_INDICATORFILLRANGE, b, bytePos(start + r.length) - b);
        ++m_markCount;
        lines.insert(r.line);
    }
    return lines;
}

bool Editor::rangesContain(const QVector<QPair<int, int>> &ranges, int start, int end)
{
    // Only the last range that begins at or before start can hold the match.
    auto it = std::upper_bound(ranges.cbegin(), ranges.cend(), start,
                               [](int position, const QPair<int, int> &range) { return position < range.first; });
    if (it == ranges.cbegin())
        return false;
    --it;
    return end <= it->second;
}

void Editor::clearMarks()
{
    send(SCI_SETINDICATORCURRENT, IND_FIND_MARK);
    send(SCI_INDICATORCLEARRANGE, 0, send(SCI_GETLENGTH));
    m_markCount = 0;
}

// Every selection that will be typed into must be visible (D2).
void Editor::revealSelections()
{
    const sptr_t n = send(SCI_GETSELECTIONS);
    for (sptr_t i = 0; i < n && !send(SCI_GETALLLINESVISIBLE); ++i)
        revealRange(send(SCI_GETSELECTIONNSTART, i), send(SCI_GETSELECTIONNEND, i));
}

// The new caret is added; the main selection stays the main one.
void Editor::addCursorAtPosition(int position)
{
    const sptr_t main = send(SCI_GETMAINSELECTION);
    const sptr_t pos = bytePos(position);
    send(SCI_ADDSELECTION, pos, pos);
    send(SCI_SETMAINSELECTION, main);
    revealSelections();
}

// Ctrl+D: with nothing selected, the word under the caret; then the next
// occurrence of the main selection, case-insensitively as before.
void Editor::selectNextOccurrence()
{
    send(SCI_TARGETWHOLEDOCUMENT);
    send(SCI_SETSEARCHFLAGS, 0);
    if (send(SCI_GETSELECTIONEMPTY))
        send(SCI_MULTIPLESELECTADDNEXT);
    send(SCI_MULTIPLESELECTADDNEXT);
    revealSelections();
    notifyCaret();
}

void Editor::selectAllOccurrences()
{
    send(SCI_TARGETWHOLEDOCUMENT);
    send(SCI_SETSEARCHFLAGS, 0);
    send(SCI_MULTIPLESELECTADDEACH);
    revealSelections();
    notifyCaret();
}

bool Editor::hasMultipleCursors() const
{
    return send(SCI_GETSELECTIONS) > 1 && !send(SCI_SELECTIONISRECTANGLE);
}

bool Editor::isColumnSelectionActive() const { return send(SCI_SELECTIONISRECTANGLE) != 0; }

// Escape: the main selection alone remains, as a stream selection.
void Editor::keepMainSelection()
{
    const sptr_t main = send(SCI_GETMAINSELECTION);
    const sptr_t caret = send(SCI_GETSELECTIONNCARET, main);
    const sptr_t anchor = send(SCI_GETSELECTIONNANCHOR, main);
    send(SCI_SETSELECTIONMODE, SC_SEL_STREAM);
    send(SCI_SETSELECTION, caret, anchor);
    send(SCI_CANCEL);
    notifyCaret();
}

void Editor::clearColumnSelection()
{
    if (isColumnSelectionActive())
        keepMainSelection();
}

// Row 28, on every caret move; Small documents only, as before.
void Editor::updateBraceMatch()
{
    if (!m_document || m_document->fileMode() != Document::SmallFile)
        return;
    const sptr_t caret = caretPos();
    auto isBrace = [this](sptr_t pos) {
        const int ch = int(send(SCI_GETCHARAT, pos));
        return pos >= 0 && ch && QByteArrayLiteral("()[]{}").contains(char(ch));
    };
    const sptr_t at = isBrace(caret) ? caret : (caret > 0 && isBrace(caret - 1) ? caret - 1 : -1);
    if (at < 0) {
        send(SCI_BRACEHIGHLIGHT, -1, -1);
        return;
    }
    const sptr_t match = send(SCI_BRACEMATCH, at, 0);
    if (match >= 0)
        send(SCI_BRACEHIGHLIGHT, at, match);
    else
        send(SCI_BRACEBADLIGHT, at);
}

// The caret goes just past the matching bracket, as it always has.
void Editor::jumpToMatchingBracket()
{
    const sptr_t caret = caretPos();
    for (sptr_t at : {caret, caret - 1}) {
        if (at < 0)
            continue;
        const sptr_t match = send(SCI_BRACEMATCH, at, 0);
        if (match >= 0) {
            setSelectionBytes(match + 1, match + 1);
            send(SCI_SCROLLCARET);
            return;
        }
    }
}

// Each diagnostic is an indicator run whose value indexes its message, so the
// dwell tip still finds it after edits move the text.
void Editor::setDiagnostics(const QVector<Diagnostic> &diagnostics)
{
    const sptr_t length = send(SCI_GETLENGTH);
    for (int ind = IND_DIAG_ERROR; ind <= IND_DIAG_HINT; ++ind) {
        send(SCI_SETINDICATORCURRENT, ind);
        send(SCI_INDICATORCLEARRANGE, 0, length);
    }
    m_diagnosticMessages.clear();
    for (const Diagnostic &d : diagnostics) {
        if (d.line < 0 || d.endLine < 0 || d.line >= lineCount() || d.endLine >= lineCount())
            continue;
        const sptr_t start = bytePos(positionFromLine(d.line + 1) + d.character);
        const sptr_t end = bytePos(positionFromLine(d.endLine + 1) + d.endCharacter);
        const int severity = qBound(1, d.severity, 4);
        m_diagnosticMessages.append(d.message);
        send(SCI_SETINDICATORCURRENT, IND_DIAG_ERROR + severity - 1);
        send(SCI_SETINDICATORVALUE, m_diagnosticMessages.size());
        send(SCI_INDICATORFILLRANGE, start, qMax<sptr_t>(1, end - start));
    }
}

void Editor::showDiagnosticTip(int x, int y)
{
    const sptr_t pos = send(SCI_POSITIONFROMPOINTCLOSE, x, y);
    if (pos < 0)
        return;
    for (int ind = IND_DIAG_ERROR; ind <= IND_DIAG_HINT; ++ind) {
        const sptr_t value = send(SCI_INDICATORVALUEAT, ind, pos);
        if (value > 0 && value <= m_diagnosticMessages.size()) {
            const QByteArray tip = m_diagnosticMessages.at(int(value) - 1).toUtf8();
            send(SCI_CALLTIPSHOW, pos, reinterpret_cast<sptr_t>(tip.constData()));
            return;
        }
    }
}

void Editor::setShowWhitespace(bool show)
{
    m_showWhitespace = show;
    send(SCI_SETVIEWWS, show ? SCWS_VISIBLEALWAYS : SCWS_INVISIBLE);
}

void Editor::setShowEOL(bool show)
{
    m_showEOL = show;
    send(SCI_SETVIEWEOL, show);
}

void Editor::setShowIndentGuide(bool show)
{
    m_showIndentGuide = show;
    send(SCI_SETINDENTATIONGUIDES, show ? SC_IV_LOOKBOTH : SC_IV_NONE);
}
