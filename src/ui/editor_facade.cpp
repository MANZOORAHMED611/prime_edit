// The Editor facade (spec 4.2), Phase B bodies on ScintillaEdit. Positions
// cross this boundary as UTF-16 code units; bytes never leave the Editor. The
// conversions go through the document's UTF-16 line-character index, so each
// is O(log lines + line length) on every tier (R1-9).
#include "editor.h"
#include "core/document.h"
#include "core/utf8scan.h"

#include <QFontMetrics>

sptr_t Editor::bytePos(int utf16) const
{
    if (utf16 <= 0)
        return 0;
    const sptr_t length = send(SCI_GETLENGTH);
    const sptr_t line = send(SCI_LINEFROMINDEXPOSITION, utf16, SC_LINECHARACTERINDEX_UTF16);
    const sptr_t lineStart = send(SCI_POSITIONFROMLINE, line);
    const sptr_t lineUtf16 = send(SCI_INDEXPOSITIONFROMLINE, line, SC_LINECHARACTERINDEX_UTF16);
    if (utf16 == lineUtf16)
        return lineStart;
    const sptr_t pos = send(SCI_POSITIONRELATIVECODEUNITS, lineStart, utf16 - lineUtf16);
    // POSITIONRELATIVECODEUNITS answers 0 past the end of the document.
    return (pos <= 0 || pos > length) ? length : pos;
}

int Editor::utf16Pos(sptr_t pos) const
{
    const sptr_t line = send(SCI_LINEFROMPOSITION, pos);
    const sptr_t lineStart = send(SCI_POSITIONFROMLINE, line);
    return int(send(SCI_INDEXPOSITIONFROMLINE, line, SC_LINECHARACTERINDEX_UTF16)
               + send(SCI_COUNTCODEUNITS, lineStart, pos));
}

QByteArray Editor::bytesInRange(sptr_t start, sptr_t end) const
{
    if (end <= start)
        return QByteArray();
    const char *p = reinterpret_cast<const char *>(send(SCI_GETRANGEPOINTER, start, end - start));
    return p ? QByteArray(p, int(end - start)) : QByteArray();
}

sptr_t Editor::caretPos() const
{
    return send(SCI_GETCURRENTPOS);
}

void Editor::setSelectionBytes(sptr_t anchor, sptr_t caret)
{
    send(SCI_SETSEL, anchor, caret);
    notifyCaret();
}

// Lines in [start, end] that a fold hides are shown (D2).
void Editor::revealRange(sptr_t start, sptr_t end)
{
    const sptr_t first = send(SCI_LINEFROMPOSITION, start);
    const sptr_t last = send(SCI_LINEFROMPOSITION, end);
    for (sptr_t line = first; line <= last && !send(SCI_GETALLLINESVISIBLE); ++line) {
        if (!send(SCI_GETLINEVISIBLE, line))
            send(SCI_ENSUREVISIBLE, line);
    }
}

// Lexes up to pos when it has not been, so fold levels can be read now.
void Editor::ensureStyledTo(sptr_t pos) const
{
    const sptr_t endStyled = send(SCI_GETENDSTYLED);
    if (pos <= endStyled)
        return;
    const sptr_t from = send(SCI_POSITIONFROMLINE, send(SCI_LINEFROMPOSITION, endStyled));
    send(SCI_COLOURISE, from, qMin(pos, send(SCI_GETLENGTH)));
}

int Editor::cursorPosition() const { return utf16Pos(caretPos()); }

void Editor::setCursorPosition(int position)
{
    const sptr_t pos = bytePos(position);
    setSelectionBytes(pos, pos);
}

bool Editor::hasSelection() const { return !send(SCI_GETSELECTIONEMPTY); }

QPair<int, int> Editor::selectionRange() const
{
    return {utf16Pos(send(SCI_GETSELECTIONSTART)), utf16Pos(send(SCI_GETSELECTIONEND))};
}

void Editor::select(int start, int end) { setSelectionBytes(bytePos(start), bytePos(end)); }

int Editor::selectionLength() const
{
    const QPair<int, int> range = selectionRange();
    return range.second - range.first;
}

void Editor::insertText(const QString &text)
{
    const QByteArray utf8 = text.toUtf8();
    send(SCI_REPLACESEL, 0, reinterpret_cast<sptr_t>(utf8.constData()));
    notifyCaret();
}

bool Editor::isEmpty() const { return send(SCI_GETLENGTH) == 0; }

// The content part of the Document's flag: the save point or a restored
// draft. Document keeps the draft flag private, so it is read as "modified
// and not only by a pending conversion"; with both a conversion and a draft
// pending at the save point this reads clean.
bool Editor::isContentModified() const
{
    if (!m_document)
        return send(SCI_GETMODIFY) != 0;
    return send(SCI_GETMODIFY) || (m_document->isModified() && !m_document->isFormatDirty());
}

bool Editor::canUndo() const { return send(SCI_CANUNDO) != 0; }
bool Editor::canRedo() const { return send(SCI_CANREDO) != 0; }

void Editor::undo()
{
    send(SCI_UNDO);
    notifyCaret();
}

void Editor::redo()
{
    send(SCI_REDO);
    notifyCaret();
}

bool Editor::isReadOnly() const { return send(SCI_GETREADONLY) != 0; }
int Editor::lineCount() const { return int(send(SCI_GETLINECOUNT)); }

int Editor::lineLength(int line) const
{
    if (line < 1 || line > lineCount())
        return 0;
    const sptr_t start = send(SCI_POSITIONFROMLINE, line - 1);
    return int(send(SCI_COUNTCODEUNITS, start, send(SCI_GETLINEENDPOSITION, line - 1)));
}

int Editor::firstVisibleLine() const { return int(send(SCI_GETFIRSTVISIBLELINE)); }
void Editor::setFirstVisibleLine(int line) { send(SCI_SETFIRSTVISIBLELINE, line); }
int Editor::linesOnScreen() const { return int(send(SCI_LINESONSCREEN)); }

QRect Editor::caretRect() const
{
    const sptr_t pos = caretPos();
    const int x = int(send(SCI_POINTXFROMPOSITION, 0, pos));
    const int y = int(send(SCI_POINTYFROMPOSITION, 0, pos));
    return QRect(x, y, int(send(SCI_GETCARETWIDTH)), int(send(SCI_TEXTHEIGHT, send(SCI_LINEFROMPOSITION, pos))));
}

void Editor::ensureCaretVisible() { send(SCI_SCROLLCARET); }
int Editor::textLength() const { return utf16Pos(send(SCI_GETLENGTH)); }

int Editor::lineFromPosition(int position) const
{
    return int(send(SCI_LINEFROMPOSITION, bytePos(position))) + 1;
}

int Editor::positionFromLine(int line) const
{
    return utf16Pos(send(SCI_POSITIONFROMLINE, qMax(0, line - 1)));
}

QString Editor::wordUnderCursor() const
{
    const sptr_t caret = caretPos();
    const sptr_t start = send(SCI_WORDSTARTPOSITION, caret, 1);
    const sptr_t end = send(SCI_WORDENDPOSITION, caret, 1);
    return Utf8Scan::toQString(bytesInRange(start, end));
}

bool Editor::isLineVisible(int line) const
{
    return line >= 1 && line <= lineCount() && send(SCI_GETLINEVISIBLE, line - 1);
}

QString Editor::lineText(int line) const
{
    if (line < 1 || line > lineCount())
        return QString();
    return Utf8Scan::toQString(bytesInRange(send(SCI_POSITIONFROMLINE, line - 1),
                                            send(SCI_GETLINEENDPOSITION, line - 1)));
}

// Descending, so each replacement leaves the earlier positions valid; one
// undo action. The caret only moves with the edits.
void Editor::replaceCharacters(const QList<int> &positions, const QString &with)
{
    const QByteArray utf8 = with.toUtf8();
    send(SCI_BEGINUNDOACTION);
    for (auto it = positions.crbegin(); it != positions.crend(); ++it) {
        const sptr_t start = bytePos(*it);
        if (utf16Pos(start) != *it)
            continue;  // the low half of a surrogate pair
        const sptr_t end = send(SCI_POSITIONAFTER, start);
        if (end <= start)
            continue;
        send(SCI_SETTARGETRANGE, start, end);
        send(SCI_REPLACETARGET, utf8.size(), reinterpret_cast<sptr_t>(utf8.constData()));
    }
    send(SCI_ENDUNDOACTION);
    notifyCaret();
}

QString Editor::rawText() const
{
    const sptr_t length = send(SCI_GETLENGTH);
    const char *p = reinterpret_cast<const char *>(send(SCI_GETCHARACTERPOINTER));
    return p ? Utf8Scan::toQString(p, length) : QString();
}

QString Editor::toPlainText() const { return rawText(); }

// A LargeFile view is never wrapped (up to 2^31 UTF-16 units to lay out),
// even when View > Word Wrap asks every editor to wrap.
void Editor::setWordWrapEnabled(bool enabled)
{
    const bool large = m_document && m_document->fileMode() == Document::LargeFile;
    send(SCI_SETWRAPMODE, enabled && !large ? SC_WRAP_WORD : SC_WRAP_NONE);
}
bool Editor::wordWrapEnabled() const { return send(SCI_GETWRAPMODE) != SC_WRAP_NONE; }

void Editor::setTabWidth(int width)
{
    m_tabWidth = width;
    send(SCI_SETTABWIDTH, width);
}

void Editor::setInsertSpaces(bool insert)
{
    m_insertSpaces = insert;
    send(SCI_SETUSETABS, !insert);
}

void Editor::zoomIn(int range)
{
    m_zoomLevel += range;
    send(SCI_SETZOOM, m_zoomLevel);
    updateMarginWidths();
}

void Editor::zoomOut(int range)
{
    m_zoomLevel = qMax(-10, m_zoomLevel - range);
    send(SCI_SETZOOM, m_zoomLevel);
    updateMarginWidths();
}

void Editor::resetZoom()
{
    m_zoomLevel = 0;
    send(SCI_SETZOOM, 0);
    updateMarginWidths();
}

// Reveals a target inside a fold, then centres it (row 9).
void Editor::goToLine(int line)
{
    if (line < 1 || line > lineCount())
        return;
    send(SCI_ENSUREVISIBLEENFORCEPOLICY, line - 1);
    send(SCI_GOTOLINE, line - 1);
    send(SCI_VERTICALCENTRECARET);
    notifyCaret();
}

int Editor::currentLine() const { return int(send(SCI_LINEFROMPOSITION, caretPos())) + 1; }

// The logical column, as Notepad++ shows it: under word wrap it still counts
// from the start of the line, not of the visual line (spec 12).
int Editor::currentColumn() const
{
    const sptr_t caret = caretPos();
    const sptr_t lineStart = send(SCI_POSITIONFROMLINE, send(SCI_LINEFROMPOSITION, caret));
    return int(send(SCI_COUNTCODEUNITS, lineStart, caret)) + 1;
}

QString Editor::selectedText() const
{
    if (send(SCI_GETSELECTIONS) > 1 || send(SCI_SELECTIONISRECTANGLE)) {
        QByteArray text(int(send(SCI_GETSELTEXT, 0, 0)) + 1, '\0');
        send(SCI_GETSELTEXT, 0, reinterpret_cast<sptr_t>(text.data()));
        return Utf8Scan::toQString(text.constData(), qstrlen(text.constData()));
    }
    return Utf8Scan::toQString(bytesInRange(send(SCI_GETSELECTIONSTART), send(SCI_GETSELECTIONEND)));
}

void Editor::replaceSelection(const QString &text) { insertText(text); }
