#pragma once

// Test driver (spec 2026-11-28-scintilla-migration §4.3). Suites drive an
// Editor only through these helpers, the public Editor facade (§4.2) and the
// Document API, never through QTextCursor or the QTextDocument. The Scintilla
// cut-over (Phase B) then rewrites these bodies and leaves the suites alone.
// Positions are UTF-16 code units from 0, as everywhere in the facade.

#include "core/document.h"
#include "ui/editor.h"

#include <QString>
#include <QTest>

// Types text as key presses, one character at a time.
inline void typeText(Editor *editor, const QString &text)
{
    QTest::keyClicks(editor, text);
}

// One key with modifiers. QTest::keyClick sets the application's global
// modifier state for the chord and clears it afterwards (spec §5.1), which is
// what a widget reading QApplication::keyboardModifiers() needs.
inline void keyChord(Editor *editor, Qt::Key key, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
{
    QTest::keyClick(editor, key, modifiers);
}

// Puts the caret at a position, with no selection.
inline void moveTo(Editor *editor, int utf16)
{
    editor->setCursorPosition(utf16);
}

// Selects [start, end): anchor at start, caret at end.
inline void selectRange(Editor *editor, int start, int end)
{
    editor->select(start, end);
}

// The editor-side modified flag (not the Document's).
inline bool contentModified(Editor *editor)
{
    return editor->isContentModified();
}

inline void undo(Editor *editor)
{
    editor->undo();
}

inline void redo(Editor *editor)
{
    editor->redo();
}

// Replaces the whole text exactly as QPlainTextEdit::setPlainText does
// (spec §4.3): the undo history is cleared, the caret goes to the start, both
// modified flags end clean, and the Document's text is left untouched until
// the next syncToDocument. AM-2: a body that also writes the PieceTable hides
// the T1.5 draft-cache bug, so this body is setPlainText and nothing else.
inline void setEditorText(Editor *editor, const QString &text)
{
    editor->setPlainText(text);
}
