// The Editor facade (spec §4.2), Phase A bodies on QPlainTextEdit. Each body
// is what callers used to write against textCursor() or the QTextDocument, so
// moving a caller onto the facade changes nothing it observes. The Scintilla
// port (SB2) rewrites these bodies and keeps the signatures.
#include "editor.h"

#include <QScrollBar>
#include <QTextBlock>
#include <QTextCursor>

int Editor::cursorPosition() const
{
    return textCursor().position();
}

void Editor::setCursorPosition(int position)
{
    QTextCursor cursor = textCursor();
    cursor.setPosition(position);
    setTextCursor(cursor);
}

bool Editor::hasSelection() const
{
    return textCursor().hasSelection();
}

QPair<int, int> Editor::selectionRange() const
{
    const QTextCursor cursor = textCursor();
    return {cursor.selectionStart(), cursor.selectionEnd()};
}

void Editor::select(int start, int end)
{
    QTextCursor cursor = textCursor();
    cursor.setPosition(start);
    cursor.setPosition(end, QTextCursor::KeepAnchor);
    setTextCursor(cursor);
}

int Editor::selectionLength() const
{
    return int(textCursor().selectedText().length());
}

void Editor::insertText(const QString &text)
{
    insertPlainText(text);
}

bool Editor::isEmpty() const
{
    return QPlainTextEdit::document()->isEmpty();
}

bool Editor::isContentModified() const
{
    return QPlainTextEdit::document()->isModified();
}

bool Editor::canUndo() const
{
    return QPlainTextEdit::document()->isUndoAvailable();
}

bool Editor::canRedo() const
{
    return QPlainTextEdit::document()->isRedoAvailable();
}

int Editor::lineCount() const
{
    return QPlainTextEdit::document()->blockCount();
}

int Editor::lineLength(int line) const
{
    const QTextBlock block = QPlainTextEdit::document()->findBlockByNumber(line - 1);
    return block.isValid() ? block.length() - 1 : 0;
}

int Editor::firstVisibleLine() const
{
    return verticalScrollBar()->value();
}

void Editor::setFirstVisibleLine(int line)
{
    verticalScrollBar()->setValue(line);
}

// The whole widget height, as the document map has always measured it.
int Editor::linesOnScreen() const
{
    return height() / fontMetrics().lineSpacing();
}

QRect Editor::caretRect() const
{
    return cursorRect();
}

void Editor::ensureCaretVisible()
{
    ensureCursorVisible();
}

// characterCount() includes the final paragraph separator; this does not.
int Editor::textLength() const
{
    return QPlainTextEdit::document()->characterCount() - 1;
}

int Editor::lineFromPosition(int position) const
{
    return QPlainTextEdit::document()->findBlock(position).blockNumber() + 1;
}

int Editor::positionFromLine(int line) const
{
    return QPlainTextEdit::document()->findBlockByNumber(line - 1).position();
}

QString Editor::wordUnderCursor() const
{
    QTextCursor cursor = textCursor();
    cursor.select(QTextCursor::WordUnderCursor);
    return cursor.selectedText();
}

// The validity check matters: QTextBlock::isVisible() reports true for an
// invalid block, and an out-of-range line must read as not visible.
bool Editor::isLineVisible(int line) const
{
    const QTextBlock block = QPlainTextEdit::document()->findBlockByNumber(line - 1);
    return block.isValid() && block.isVisible();
}

QString Editor::lineText(int line) const
{
    const QTextBlock block = QPlainTextEdit::document()->findBlockByNumber(line - 1);
    return block.isValid() ? block.text() : QString();
}

void Editor::replaceCharacters(const QList<int> &positions, const QString &with)
{
    QTextDocument *text = QPlainTextEdit::document();
    QTextCursor cursor(text);
    cursor.beginEditBlock();
    for (auto it = positions.crbegin(); it != positions.crend(); ++it) {
        const int pos = *it;
        const QChar ch = text->characterAt(pos);
        if (ch.isLowSurrogate() && text->characterAt(pos - 1).isHighSurrogate()) continue;
        const int length = (ch.isHighSurrogate() && text->characterAt(pos + 1).isLowSurrogate()) ? 2 : 1;
        cursor.setPosition(pos);
        cursor.setPosition(pos + length, QTextCursor::KeepAnchor);
        cursor.insertText(with);
    }
    cursor.endEditBlock();
}
