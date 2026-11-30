// Home and End on a wrapped line, as Notepad++ binds them (Parameters.cpp,
// scintKeyDefs): Home = SCI_VCHOMEWRAP, Shift+Home = SCI_VCHOMEWRAPEXTEND,
// End = SCI_LINEENDWRAP, Shift+End = SCI_LINEENDWRAPEXTEND. Alt+Home/End are
// the display-row commands and Alt+Shift the rectangular ones, which are
// Scintilla's own defaults. 1.1.0 left End on SCI_LINEEND, so with Word Wrap
// on it jumped to the end of the logical line and a second End did nothing.
#include "support.h"

#include "core/document.h"
#include "core/macrorecorder.h"
#include "editor_driver.h"
#include "ui/editor.h"

#include <ScintillaEdit.h>

#include <QApplication>

namespace {

constexpr int kIndent = 4;

// One logical line of about 850 characters, indented, then a short line.
QString longLineText()
{
    QString line(kIndent, QLatin1Char(' '));
    while (line.size() < 850)
        line += QStringLiteral("word ");
    return line + QStringLiteral("\ntail");
}

sptr_t sci(Editor *editor, unsigned int message, uptr_t w = 0, sptr_t l = 0)
{
    return static_cast<ScintillaEditBase *>(editor)->send(message, w, l);
}

int rowY(Editor *editor, int pos)
{
    return int(sci(editor, SCI_POINTYFROMPOSITION, 0, pos));
}

int lineEnd(Editor *editor)
{
    return int(sci(editor, SCI_GETLINEENDPOSITION, 0));
}

QByteArray where(Editor *editor)
{
    const int caret = editor->cursorPosition();
    return QStringLiteral("caret=%1 anchor=%2 lineEnd=%3 y(caret)=%4 y(0)=%5 y(end)=%6")
        .arg(caret)
        .arg(int(sci(editor, SCI_GETANCHOR)))
        .arg(lineEnd(editor))
        .arg(rowY(editor, caret))
        .arg(rowY(editor, 0))
        .arg(rowY(editor, lineEnd(editor)))
        .toUtf8();
}

// The caret is the last position of the visual row that holds pos.
bool atEndOfRowOf(Editor *editor, int pos)
{
    const int caret = editor->cursorPosition();
    return caret < lineEnd(editor) && rowY(editor, caret) == rowY(editor, pos)
        && rowY(editor, caret + 1) > rowY(editor, pos);
}

// The caret is the first position of the visual row that holds pos.
bool atStartOfRowOf(Editor *editor, int pos)
{
    const int caret = editor->cursorPosition();
    return caret > 0 && rowY(editor, caret) == rowY(editor, pos) && rowY(editor, caret - 1) < rowY(editor, pos);
}

struct WrappedFixture {
    Document doc;
    Editor *editor = nullptr;
    explicit WrappedFixture(bool wrap)
    {
        doc.setText(longLineText());
        doc.setModified(false);
        editor = new Editor(&doc);
        editor->resize(800, 600);
        editor->setWordWrapEnabled(wrap);
        editor->show();
        editor->setFocus();
        editor->viewport()->repaint();
        QApplication::processEvents();
    }
    ~WrappedFixture() { delete editor; }
};

} // namespace

class TestWrapHomeEnd : public QObject
{
    Q_OBJECT

private slots:
    void fixtureWraps()
    {
        WrappedFixture f(true);
        QVERIFY2(sci(f.editor, SCI_WRAPCOUNT, 0) >= 3, where(f.editor).constData());
    }

    // End: end of the first visual row; End again: end of the logical line.
    void endGoesToRowEndThenLineEnd()
    {
        WrappedFixture f(true);
        moveTo(f.editor, 0);
        keyChord(f.editor, Qt::Key_End);
        QVERIFY2(atEndOfRowOf(f.editor, 0), where(f.editor).constData());
        keyChord(f.editor, Qt::Key_End);
        QVERIFY2(f.editor->cursorPosition() == lineEnd(f.editor), where(f.editor).constData());
    }

    // Home from the logical end: start of the last visual row; Home again:
    // the first non-blank of the logical line.
    void homeGoesToRowStartThenIndent()
    {
        WrappedFixture f(true);
        moveTo(f.editor, lineEnd(f.editor));
        keyChord(f.editor, Qt::Key_Home);
        QVERIFY2(atStartOfRowOf(f.editor, lineEnd(f.editor)), where(f.editor).constData());
        keyChord(f.editor, Qt::Key_Home);
        QVERIFY2(f.editor->cursorPosition() == kIndent, where(f.editor).constData());
    }

    void shiftEndExtendsToRowEndThenLineEnd()
    {
        WrappedFixture f(true);
        moveTo(f.editor, 0);
        keyChord(f.editor, Qt::Key_End, Qt::ShiftModifier);
        QVERIFY2(atEndOfRowOf(f.editor, 0), where(f.editor).constData());
        QCOMPARE(int(sci(f.editor, SCI_GETANCHOR)), 0);
        keyChord(f.editor, Qt::Key_End, Qt::ShiftModifier);
        QVERIFY2(f.editor->cursorPosition() == lineEnd(f.editor), where(f.editor).constData());
        QCOMPARE(int(sci(f.editor, SCI_GETANCHOR)), 0);
    }

    void shiftHomeExtendsToRowStartThenIndent()
    {
        WrappedFixture f(true);
        const int end = lineEnd(f.editor);
        moveTo(f.editor, end);
        keyChord(f.editor, Qt::Key_Home, Qt::ShiftModifier);
        QVERIFY2(atStartOfRowOf(f.editor, end), where(f.editor).constData());
        QCOMPARE(int(sci(f.editor, SCI_GETANCHOR)), end);
        keyChord(f.editor, Qt::Key_Home, Qt::ShiftModifier);
        QVERIFY2(f.editor->cursorPosition() == kIndent, where(f.editor).constData());
        QCOMPARE(int(sci(f.editor, SCI_GETANCHOR)), end);
    }

    // Alt+End / Alt+Home are the display-row commands: they never leave the row.
    void altEndAndAltHomeStayOnTheRow()
    {
        WrappedFixture f(true);
        moveTo(f.editor, 0);
        keyChord(f.editor, Qt::Key_End, Qt::AltModifier);
        QVERIFY2(atEndOfRowOf(f.editor, 0), where(f.editor).constData());
        const int rowEnd = f.editor->cursorPosition();
        keyChord(f.editor, Qt::Key_End, Qt::AltModifier);
        QVERIFY2(f.editor->cursorPosition() == rowEnd, where(f.editor).constData());
        const int end = lineEnd(f.editor);
        moveTo(f.editor, end);
        keyChord(f.editor, Qt::Key_Home, Qt::AltModifier);
        QVERIFY2(atStartOfRowOf(f.editor, end), where(f.editor).constData());
    }

    void altShiftEndIsRectangular()
    {
        WrappedFixture f(true);
        moveTo(f.editor, 0);
        keyChord(f.editor, Qt::Key_End, Qt::AltModifier | Qt::ShiftModifier);
        QCOMPARE(int(sci(f.editor, SCI_GETSELECTIONMODE)), int(SC_SEL_RECTANGLE));
        QVERIFY2(f.editor->cursorPosition() == lineEnd(f.editor), where(f.editor).constData());
    }

    // Wrap off: End is the end of the line, Home its first non-blank.
    void wrapOffUnchanged()
    {
        WrappedFixture f(false);
        QCOMPARE(int(sci(f.editor, SCI_WRAPCOUNT, 0)), 1);
        moveTo(f.editor, 0);
        keyChord(f.editor, Qt::Key_End);
        QVERIFY2(f.editor->cursorPosition() == lineEnd(f.editor), where(f.editor).constData());
        keyChord(f.editor, Qt::Key_Home);
        QVERIFY2(f.editor->cursorPosition() == kIndent, where(f.editor).constData());
        keyChord(f.editor, Qt::Key_Home, Qt::ShiftModifier);
        QCOMPARE(f.editor->cursorPosition(), 0);
        QCOMPARE(int(sci(f.editor, SCI_GETANCHOR)), kIndent);
    }

    // A recorded End replays as the same wrap-aware command.
    void macroReplaysWrapAwareEnd()
    {
        WrappedFixture f(true);
        MacroRecorder::instance().clear();
        moveTo(f.editor, 0);
        MacroRecorder::instance().startRecording();
        keyChord(f.editor, Qt::Key_End);
        typeText(f.editor, QStringLiteral("X"));
        MacroRecorder::instance().stopRecording();
        const int recordedAt = f.editor->toPlainText().indexOf(QLatin1Char('X'));
        QVERIFY2(recordedAt > 0 && recordedAt < lineEnd(f.editor) - 1, where(f.editor).constData());
        f.editor->setPlainText(longLineText());
        moveTo(f.editor, 0);
        MacroRecorder::instance().playback(f.editor);
        QCOMPARE(f.editor->toPlainText().indexOf(QLatin1Char('X')), recordedAt);
        MacroRecorder::instance().clear();
    }
};

PRIMEEDIT_REGRESSION_MAIN(TestWrapHomeEnd)

#include "test_wrap_home_end.moc"
