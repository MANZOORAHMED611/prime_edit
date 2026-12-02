// Margins, markers, bookmarks, the git gutter and folding (spec 3.7.1 rows
// 2-5, 41). Widths are in logical pixels, which Qt scales on HiDPI; the
// bookmark and fold margins also grow with the line height, so zoom and large
// fonts keep their markers in proportion. Markers are vector shapes Scintilla
// sizes to the line, so they stay sharp at any scale.
#include "editor.h"
#include "editorids.h"
#include "core/document.h"

#include <algorithm>

using namespace EditorIds;

void Editor::setupMargins()
{
    send(SCI_SETMARGINS, 4);
    send(SCI_SETMARGINTYPEN, MARGIN_LINE_NUMBERS, SC_MARGIN_NUMBER);
    send(SCI_SETMARGINTYPEN, MARGIN_BOOKMARKS, SC_MARGIN_SYMBOL);
    send(SCI_SETMARGINMASKN, MARGIN_BOOKMARKS, MASK_BOOKMARK);
    send(SCI_SETMARGINSENSITIVEN, MARGIN_BOOKMARKS, 1);
    send(SCI_SETMARGINTYPEN, MARGIN_GIT, SC_MARGIN_SYMBOL);
    send(SCI_SETMARGINMASKN, MARGIN_GIT, MASK_GIT);
    send(SCI_SETMARGINTYPEN, MARGIN_FOLD, SC_MARGIN_SYMBOL);
    send(SCI_SETMARGINMASKN, MARGIN_FOLD, SC_MASK_FOLDERS);
    send(SCI_SETMARGINSENSITIVEN, MARGIN_FOLD, 1);
    send(SCI_SETMARGINMASKN, MARGIN_LINE_NUMBERS, 0);
    send(SCI_SETMARGINLEFT, 0, 2);
}

// Arrow heads with a thin tree line along the folded extent (owner's look
// direction, 2026-11-29), not the old boxed plus/minus; the line under a
// collapsed header shows where its body is.
void Editor::setupMarkers()
{
    send(SCI_MARKERDEFINE, SC_MARKNUM_FOLDEROPEN, SC_MARK_ARROWDOWN);
    send(SCI_MARKERDEFINE, SC_MARKNUM_FOLDER, SC_MARK_ARROW);
    send(SCI_MARKERDEFINE, SC_MARKNUM_FOLDERSUB, SC_MARK_VLINE);
    send(SCI_MARKERDEFINE, SC_MARKNUM_FOLDERTAIL, SC_MARK_LCORNER);
    send(SCI_MARKERDEFINE, SC_MARKNUM_FOLDEREND, SC_MARK_ARROW);
    send(SCI_MARKERDEFINE, SC_MARKNUM_FOLDEROPENMID, SC_MARK_ARROWDOWN);
    send(SCI_MARKERDEFINE, SC_MARKNUM_FOLDERMIDTAIL, SC_MARK_TCORNER);
    for (int m = SC_MARKNUM_FOLDEREND; m <= SC_MARKNUM_FOLDEROPEN; ++m)
        send(SCI_MARKERSETSTROKEWIDTH, m, 100);  // one logical pixel
    send(SCI_MARKERENABLEHIGHLIGHT, 1);
    send(SCI_MARKERDEFINE, MARK_BOOKMARK, SC_MARK_BOOKMARK);
    send(SCI_MARKERSETFORE, MARK_BOOKMARK, 0xFF9933);  // BGR of #3399FF
    send(SCI_MARKERSETBACK, MARK_BOOKMARK, 0xFF9933);
    const struct { int marker; sptr_t bgr; } git[] = {
        {MARK_GIT_ADDED, 0x40CC2E}, {MARK_GIT_MODIFIED, 0x00DCFF}, {MARK_GIT_DELETED, 0x3641FF}};
    for (const auto &g : git) {
        send(SCI_MARKERDEFINE, g.marker, SC_MARK_FULLRECT);
        send(SCI_MARKERSETBACK, g.marker, g.bgr);
    }
}

// Line numbers get the width of the widest number plus padding; LargeFile
// views keep no bookmark or fold margin, as before.
void Editor::updateMarginWidths()
{
    const bool large = m_document && m_document->fileMode() == Document::LargeFile;
    const int lineHeight = int(send(SCI_TEXTHEIGHT, 0));
    const int symbolWidth = qMax(BOOKMARK_MARGIN_WIDTH, lineHeight);
    int numberWidth = 0;
    if (m_lineNumbersVisible) {
        const QByteArray digits = "_" + QByteArray(QByteArray::number(qMax(1, lineCount())).size(), '9');
        numberWidth = int(send(SCI_TEXTWIDTH, STYLE_LINENUMBER, reinterpret_cast<sptr_t>(digits.constData()))) + 4;
    }
    send(SCI_SETMARGINWIDTHN, MARGIN_LINE_NUMBERS, numberWidth);
    send(SCI_SETMARGINWIDTHN, MARGIN_BOOKMARKS, large ? 0 : symbolWidth);
    const bool git = m_gitGutter && m_gitGutter->hasChanges();
    send(SCI_SETMARGINWIDTHN, MARGIN_GIT, git ? GIT_MARGIN_WIDTH : 0);
    const bool fold = m_foldingEnabled && !large;
    send(SCI_SETMARGINWIDTHN, MARGIN_FOLD, fold ? qMax(FOLD_MARGIN_WIDTH, lineHeight) : 0);
}

void Editor::setLineNumbersVisible(bool visible)
{
    m_lineNumbersVisible = visible;
    updateMarginWidths();
}

void Editor::onMarginClick(sptr_t position, int margin)
{
    if (margin == MARGIN_BOOKMARKS)
        toggleBookmark(int(send(SCI_LINEFROMPOSITION, position)) + 1);
}

void Editor::toggleBookmark(int line)
{
    if (line < 1 || line > lineCount())
        return;
    if (send(SCI_MARKERGET, line - 1) & MASK_BOOKMARK)
        send(SCI_MARKERDELETE, line - 1, MARK_BOOKMARK);
    else
        send(SCI_MARKERADD, line - 1, MARK_BOOKMARK);
}

void Editor::nextBookmark()
{
    sptr_t line = send(SCI_MARKERNEXT, currentLine(), MASK_BOOKMARK);
    if (line < 0)
        line = send(SCI_MARKERNEXT, 0, MASK_BOOKMARK);
    if (line >= 0)
        goToLine(int(line) + 1);
}

void Editor::previousBookmark()
{
    sptr_t line = send(SCI_MARKERPREVIOUS, currentLine() - 2, MASK_BOOKMARK);
    if (line < 0)
        line = send(SCI_MARKERPREVIOUS, lineCount() - 1, MASK_BOOKMARK);
    if (line >= 0)
        goToLine(int(line) + 1);
}

void Editor::clearBookmarks() { send(SCI_MARKERDELETEALL, MARK_BOOKMARK); }

QSet<int> Editor::bookmarks() const
{
    QSet<int> lines;
    for (sptr_t line = send(SCI_MARKERNEXT, 0, MASK_BOOKMARK); line >= 0;
         line = send(SCI_MARKERNEXT, line + 1, MASK_BOOKMARK))
        lines.insert(int(line) + 1);
    return lines;
}

void Editor::setBookmarks(const QSet<int> &lines)
{
    send(SCI_MARKERDELETEALL, MARK_BOOKMARK);
    for (int line : lines) {
        if (line >= 1 && line <= lineCount())
            send(SCI_MARKERADD, line - 1, MARK_BOOKMARK);
    }
}

// Small and Medium documents only: a diff of a LargeFile view is pointless.
void Editor::updateGitGutter()
{
    if (!m_document || m_document->filePath().isEmpty() || m_document->fileMode() == Document::LargeFile)
        return;
    // Never null: null tells the gutter to diff the saved file, and an
    // emptied buffer must be diffed as empty.
    const QString text = rawText();
    m_gitGutter->updateForFile(m_document->filePath(), text.isNull() ? QStringLiteral("") : text,
                               m_document->encoding());
}

void Editor::applyGitMarkers()
{
    send(SCI_MARKERDELETEALL, MARK_GIT_ADDED);
    send(SCI_MARKERDELETEALL, MARK_GIT_MODIFIED);
    send(SCI_MARKERDELETEALL, MARK_GIT_DELETED);
    const int lines = lineCount();
    for (int line = 1; line <= lines && m_gitGutter->hasChanges(); ++line) {
        if (!m_gitGutter->hasChangeAt(line))
            continue;
        const GitLineChange::Type type = m_gitGutter->lineStatus(line);
        const int marker = type == GitLineChange::Added ? MARK_GIT_ADDED
                         : type == GitLineChange::Modified ? MARK_GIT_MODIFIED : MARK_GIT_DELETED;
        send(SCI_MARKERADD, line - 1, marker);
    }
    updateMarginWidths();
}

void Editor::setFoldingEnabled(bool enabled)
{
    m_foldingEnabled = enabled;
    updateMarginWidths();
}

int Editor::lastFoldLine(int header) const
{
    return int(send(SCI_GETLASTCHILD, header, -1));
}

bool Editor::isFoldableLine(int line) const
{
    if (line < 0 || line >= lineCount())
        return false;
    ensureStyledTo(send(SCI_POSITIONFROMLINE, qMin(line + 2, lineCount())));
    return (send(SCI_GETFOLDLEVEL, line) & SC_FOLDLEVELHEADERFLAG) && lastFoldLine(line) > line;
}

// Derived, never stored: a collapsed header whose next line is hidden.
bool Editor::isFoldedLine(int line) const
{
    if (line < 0 || line + 1 >= lineCount())
        return false;
    return (send(SCI_GETFOLDLEVEL, line) & SC_FOLDLEVELHEADERFLAG) && !send(SCI_GETFOLDEXPANDED, line)
        && !send(SCI_GETLINEVISIBLE, line + 1);
}

QList<int> Editor::foldedRegions() const
{
    QList<int> headers;
    if (send(SCI_GETALLLINESVISIBLE))
        return headers;
    for (sptr_t line = send(SCI_CONTRACTEDFOLDNEXT, 0); line >= 0;
         line = send(SCI_CONTRACTEDFOLDNEXT, line + 1)) {
        if (isFoldedLine(int(line)))
            headers.append(int(line));
    }
    return headers;
}

// A caret or selection inside the body would sit in hidden text, so it moves
// to the end of the header first; extra carets are dropped.
void Editor::parkCaretOutside(int header, int lastLine)
{
    const sptr_t bodyStart = send(SCI_POSITIONFROMLINE, header + 1);
    const sptr_t bodyEnd = send(SCI_GETLINEENDPOSITION, lastLine);
    const sptr_t start = send(SCI_GETSELECTIONSTART);
    const sptr_t end = send(SCI_GETSELECTIONEND);
    if (send(SCI_GETSELECTIONS) > 1 || (end >= bodyStart && start <= bodyEnd)) {
        const sptr_t parked = send(SCI_GETLINEENDPOSITION, header);
        send(SCI_SETSEL, parked, parked);
        m_lastCaret = m_lastAnchor = parked;  // a park is not a caret move into text
        emit cursorPositionChanged();
    }
}

void Editor::foldAt(int line)
{
    if (!isFoldableLine(line) || isFoldedLine(line))
        return;
    parkCaretOutside(line, lastFoldLine(line));
    send(SCI_FOLDLINE, line, SC_FOLDACTION_CONTRACT);
}

void Editor::unfoldAt(int line)
{
    if (isFoldedLine(line))
        send(SCI_FOLDCHILDREN, line, SC_FOLDACTION_EXPAND);
}

void Editor::toggleFoldAt(int line)
{
    if (isFoldedLine(line))
        unfoldAt(line);
    else
        foldAt(line);
}

// Every header, nested ones too, as the old per-line foldAt loop did.
void Editor::foldAll()
{
    send(SCI_COLOURISE, 0, -1);
    sptr_t top = -1;
    for (sptr_t p = send(SCI_LINEFROMPOSITION, caretPos()); p >= 0; p = send(SCI_GETFOLDPARENT, p))
        top = p;
    if (top >= 0 && lastFoldLine(int(top)) > top)
        parkCaretOutside(int(top), lastFoldLine(int(top)));
    send(SCI_FOLDALL, SC_FOLDACTION_CONTRACT | SC_FOLDACTION_CONTRACT_EVERY_LEVEL);
}

void Editor::unfoldAll() { send(SCI_FOLDALL, SC_FOLDACTION_EXPAND); }
void Editor::toggleFoldAtCursor() { toggleFoldAt(foldHeaderFor(currentLine() - 1)); }

int Editor::foldHeaderFor(int line) const
{
    if (isFoldableLine(line))  // styles through line + 2, so levels are known
        return line;
    if (line < 0 || line >= lineCount())
        return -1;
    return int(send(SCI_GETFOLDPARENT, line));
}
