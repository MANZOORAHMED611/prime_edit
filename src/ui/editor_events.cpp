// Keyboard, mouse, wheel and drop handling on top of Scintilla's own (spec
// 3.7.1 rows 8, 14, 16, 21, 27, 30, 31, 32, 33, 38). Navigation, selection,
// Tab and Shift+Tab, and typing into every selection are Scintilla's; the
// overrides add today's bindings and behaviours around them.
#include "editor.h"
#include "core/document.h"
#include "core/macrorecorder.h"

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QWheelEvent>

#include <cstring>

namespace {

const char kOpeners[] = "([{\"'`";
const char kClosers[] = ")]}\"'`";

} // namespace

void Editor::keyPressEvent(QKeyEvent *event)
{
    if (handleCompletionKey(event))
        return;
    MacroRecorder::instance().recordKeyEvent(event);
    if (handleShortcut(event))
        return;
    const bool editable = !isReadOnly() && send(SCI_GETSELECTIONS) == 1;
    if (editable && m_autoCloseBrackets) {
        if (handleAutoClose(event->text()))
            return;
        if (event->key() == Qt::Key_Backspace && handlePairBackspace())
            return;
    }
    if (editable && event->key() == Qt::Key_Tab && tryExpandSnippet())
        return;
    ScintillaEdit::keyPressEvent(event);
    notifyCaret();
    if (event->text().isEmpty() || !m_completionTimer)
        return;
    const QChar ch = event->text().at(0);
    const bool small = m_document && m_document->fileMode() == Document::SmallFile;
    if (small && (ch.isLetterOrNumber() || ch == QLatin1Char('_') || ch == QLatin1Char('/') || ch == QLatin1Char('.'))) {
        m_completionTimer->start();
    } else {
        m_completionTimer->stop();
        if (m_completionPopup && m_completionPopup->isVisible())
            m_completionPopup->hide();
    }
}

bool Editor::handleCompletionKey(QKeyEvent *event)
{
    if (!m_completionPopup || !m_completionPopup->isVisible())
        return false;
    switch (event->key()) {
    case Qt::Key_Escape: m_completionPopup->hide(); return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Tab: m_completionPopup->acceptCurrent(); return true;
    case Qt::Key_Down: m_completionPopup->selectNext(); return true;
    case Qt::Key_Up: m_completionPopup->selectPrevious(); return true;
    default: return false;
    }
}

// Today's bindings (Q4): Ctrl+D next occurrence, Ctrl+Shift+L all; Escape
// leaves only the main selection; Ctrl+V over a rectangle pastes one
// clipboard line per row.
bool Editor::handleShortcut(QKeyEvent *event)
{
    const Qt::KeyboardModifiers mods = event->modifiers();
    const bool ctrl = mods & Qt::ControlModifier;
    const bool shift = mods & Qt::ShiftModifier;
    if (event->key() == Qt::Key_D && ctrl && !shift) {
        selectNextOccurrence();
        return true;
    }
    if (event->key() == Qt::Key_L && ctrl && shift) {
        selectAllOccurrences();
        return true;
    }
    if (event->key() == Qt::Key_Escape && send(SCI_GETSELECTIONS) > 1) {
        keepMainSelection();
        return true;
    }
    if (event->key() == Qt::Key_V && ctrl && !shift && isColumnSelectionActive() && !isReadOnly()) {
        pasteAtColumn();
        return true;
    }
    // Scintilla's own Ctrl+V and Shift+Insert would paste unchecked (B13).
    // Exact chords only: Ctrl+Alt+V or Ctrl+Meta+V are not paste.
    const Qt::KeyboardModifiers chord = mods & ~Qt::KeypadModifier;
    if ((event->key() == Qt::Key_V && chord == Qt::ControlModifier)
        || (event->key() == Qt::Key_Insert && chord == Qt::ShiftModifier)) {
        paste();
        return true;
    }
    return false;
}

bool Editor::canPaste() const
{
    const QMimeData *data = QApplication::clipboard()->mimeData();
    return !isReadOnly() && data && data->hasText();
}

void Editor::paste()
{
    if (!canPaste())
        return;
    ScintillaEdit::paste();
    notifyCaret();
}

// Scintilla's own menu, with the same items, except that Paste goes through
// paste() and is offered only when canPaste() (B13).
void Editor::contextMenuEvent(QContextMenuEvent *event)
{
    const QPoint at = viewport()->mapFrom(this, event->pos());
    const sptr_t pos = send(SCI_POSITIONFROMPOINT, at.x(), at.y());
    if (send(SCI_GETSELECTIONEMPTY) || pos < send(SCI_GETSELECTIONSTART) || pos > send(SCI_GETSELECTIONEND))
        send(SCI_SETEMPTYSELECTION, pos);
    const bool writable = !isReadOnly();
    const bool selected = hasSelection();
    QMenu menu(this);
    QAction *undoItem = menu.addAction(tr("Undo"));
    undoItem->setEnabled(writable && canUndo());
    QAction *redoItem = menu.addAction(tr("Redo"));
    redoItem->setEnabled(writable && canRedo());
    menu.addSeparator();
    QAction *cutItem = menu.addAction(tr("Cut"));
    cutItem->setEnabled(writable && selected);
    QAction *copyItem = menu.addAction(tr("Copy"));
    copyItem->setEnabled(selected);
    QAction *pasteItem = menu.addAction(tr("Paste"));
    pasteItem->setEnabled(canPaste());
    QAction *deleteItem = menu.addAction(tr("Delete"));
    deleteItem->setEnabled(writable && selected);
    menu.addSeparator();
    QAction *selectAllItem = menu.addAction(tr("Select All"));
    QAction *chosen = menu.exec(event->globalPos());
    if (chosen == undoItem) undo();
    else if (chosen == redoItem) redo();
    else if (chosen == cutItem) cut();
    else if (chosen == copyItem) copy();
    else if (chosen == pasteItem) paste();
    else if (chosen == deleteItem) send(SCI_CLEAR);
    else if (chosen == selectAllItem) selectAll();
    notifyCaret();
    event->accept();
}

// Row 27: typing a closer before the same closer steps over it; an opener is
// closed when the next character is a space, a closer or the line end, and a
// quote is not closed inside a string.
bool Editor::handleAutoClose(const QString &typed)
{
    if (typed.size() != 1 || typed.at(0).unicode() > 0x7F || !typed.at(0).isPrint())
        return false;
    const char ch = char(typed.at(0).unicode());
    const sptr_t caret = caretPos();
    const char next = char(send(SCI_GETCHARAT, caret));
    if (std::strchr(kClosers, ch) && next == ch && send(SCI_GETSELECTIONEMPTY)) {
        setSelectionBytes(caret + 1, caret + 1);
        return true;
    }
    const char *opener = std::strchr(kOpeners, ch);
    if (!opener || !send(SCI_GETSELECTIONEMPTY))
        return false;
    const bool closeable = next == 0 || next == ' ' || next == '\t' || next == '\n' || next == '\r'
                        || std::strchr(")]}", next);
    const int line = currentLine();
    if (!closeable || (std::strchr("\"'`", ch) && isInsideString(line, currentColumn() - 1)))
        return false;
    const char pair[3] = {ch, kClosers[opener - kOpeners], 0};
    send(SCI_BEGINUNDOACTION);
    send(SCI_REPLACESEL, 0, reinterpret_cast<sptr_t>(pair));
    send(SCI_ENDUNDOACTION);
    setSelectionBytes(caret + 1, caret + 1);
    return true;
}

// Backspace between an empty pair deletes both.
bool Editor::handlePairBackspace()
{
    const sptr_t caret = caretPos();
    if (caret <= 0 || !send(SCI_GETSELECTIONEMPTY))
        return false;
    const char before = char(send(SCI_GETCHARAT, caret - 1));
    const char after = char(send(SCI_GETCHARAT, caret));
    const char *opener = before ? std::strchr(kOpeners, before) : nullptr;
    if (!opener || kClosers[opener - kOpeners] != after)
        return false;
    send(SCI_DELETERANGE, caret - 1, 2);
    notifyCaret();
    return true;
}

// An odd count of unescaped quotes before the column means inside a string.
bool Editor::isInsideString(int line, int column) const
{
    const QString text = lineText(line).left(column);
    int counts[3] = {0, 0, 0};
    for (int i = 0; i < text.size(); ++i) {
        const int kind = QStringLiteral("'\"`").indexOf(text.at(i));
        if (kind >= 0 && (i == 0 || text.at(i - 1) != QLatin1Char('\\')))
            ++counts[kind];
    }
    return counts[0] % 2 || counts[1] % 2 || counts[2] % 2;
}

// Row 30: each caret that just made a new line gets the previous line's
// leading whitespace, exactly as typed there. Descending, so earlier carets
// keep their positions.
void Editor::autoIndentNewLines()
{
    const sptr_t n = send(SCI_GETSELECTIONS);
    send(SCI_BEGINUNDOACTION);
    for (sptr_t i = n - 1; i >= 0; --i) {
        const sptr_t caret = send(SCI_GETSELECTIONNCARET, i);
        const sptr_t line = send(SCI_LINEFROMPOSITION, caret);
        if (line == 0 || caret != send(SCI_POSITIONFROMLINE, line))
            continue;
        const QByteArray prev = bytesInRange(send(SCI_POSITIONFROMLINE, line - 1), send(SCI_GETLINEENDPOSITION, line - 1));
        int len = 0;
        while (len < prev.size() && (prev.at(len) == ' ' || prev.at(len) == '\t'))
            ++len;
        if (len == 0)
            continue;
        send(SCI_INSERTTEXT, caret, reinterpret_cast<sptr_t>(prev.left(len).constData()));
        send(SCI_SETSELECTIONNCARET, i, caret + len);
        send(SCI_SETSELECTIONNANCHOR, i, caret + len);
    }
    send(SCI_ENDUNDOACTION);
}

// Ctrl+wheel zooms through zoomIn/zoomOut so m_zoomLevel stays in step.
void Editor::wheelEvent(QWheelEvent *event)
{
    if (event->modifiers() & Qt::ControlModifier) {
        const int delta = event->angleDelta().y();
        if (delta > 0)
            zoomIn();
        else if (delta < 0)
            zoomOut();
        event->accept();
        return;
    }
    ScintillaEdit::wheelEvent(event);
}

// Ctrl+click goes to the definition (Q4: not Scintilla's add-a-caret);
// Alt+press starts a rectangle, or adds a caret if the mouse does not drag.
bool Editor::selectionPasteAllowed(bool supportsSelection, const QMimeData *selection)
{
    return supportsSelection && selection && selection->hasText();
}

void Editor::mousePressEvent(QMouseEvent *event)
{
    // Scintilla pastes PRIMARY on a middle click without checking it (B13).
    QClipboard *clipboard = QApplication::clipboard();
    if (event->button() == Qt::MiddleButton && clipboard->supportsSelection()
        && !selectionPasteAllowed(true, clipboard->mimeData(QClipboard::Selection))) {
        event->accept();
        return;
    }
    if (event->button() == Qt::LeftButton && (event->modifiers() & Qt::ControlModifier)) {
        const sptr_t pos = send(SCI_POSITIONFROMPOINT, event->pos().x(), event->pos().y());
        setSelectionBytes(pos, pos);
        requestGotoDefinition();
        return;
    }
    m_altClickPending = event->button() == Qt::LeftButton && (event->modifiers() & Qt::AltModifier);
    if (m_altClickPending) {
        m_altClickPos = event->pos();
        m_selectionsBeforeAlt.clear();
        for (sptr_t i = 0; i < send(SCI_GETSELECTIONS); ++i)
            m_selectionsBeforeAlt.append({send(SCI_GETSELECTIONNANCHOR, i), send(SCI_GETSELECTIONNCARET, i)});
    }
    ScintillaEdit::mousePressEvent(event);
}

void Editor::mouseReleaseEvent(QMouseEvent *event)
{
    ScintillaEdit::mouseReleaseEvent(event);
    if (m_altClickPending && event->button() == Qt::LeftButton) {
        m_altClickPending = false;
        if ((event->pos() - m_altClickPos).manhattanLength() <= 3)
            addCaretAt(event->pos());
    }
    notifyCaret();
}

// Restores the selections the Alt+press replaced, then adds the new caret.
void Editor::addCaretAt(const QPoint &point)
{
    const sptr_t pos = send(SCI_POSITIONFROMPOINT, point.x(), point.y());
    send(SCI_SETSELECTIONMODE, SC_SEL_STREAM);
    send(SCI_CANCEL);
    for (int i = 0; i < m_selectionsBeforeAlt.size(); ++i) {
        const auto &s = m_selectionsBeforeAlt.at(i);
        if (i == 0)
            send(SCI_SETSELECTION, s.second, s.first);
        else
            send(SCI_ADDSELECTION, s.second, s.first);
    }
    if (m_selectionsBeforeAlt.isEmpty())
        send(SCI_SETSELECTION, pos, pos);
    else
        send(SCI_ADDSELECTION, pos, pos);
    send(SCI_SETMAINSELECTION, 0);
    revealSelections();
}

// Row 38: a file dropped on the editor opens in the window, exactly as a drop
// on the window does; text drops stay Scintilla's.
void Editor::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls())
        event->acceptProposedAction();
    else
        ScintillaEdit::dragEnterEvent(event);
}

void Editor::dragMoveEvent(QDragMoveEvent *event)
{
    if (event->mimeData()->hasUrls())
        event->acceptProposedAction();
    else
        ScintillaEdit::dragMoveEvent(event);
}

void Editor::dropEvent(QDropEvent *event)
{
    if (event->mimeData()->hasUrls()) {
        // What MainWindow::dropEvent does, queued: opening the file may close
        // this (empty, untitled) tab, which must not happen inside its handler.
        // A folder becomes the folder pane's root (openDroppedPath).
        for (const QUrl &url : event->mimeData()->urls()) {
            if (url.isLocalFile())
                QMetaObject::invokeMethod(window(), "openDroppedPath", Qt::QueuedConnection, Q_ARG(QString, url.toLocalFile()));
        }
        event->acceptProposedAction();
        return;
    }
    ScintillaEdit::dropEvent(event);
    notifyCaret();
}
