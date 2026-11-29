// S0 probe (spec 2026-11-28-scintilla-migration.md, section 5.1, R1-12).
//
// ScintillaEditBase::keyPressEvent reads QApplication::keyboardModifiers(), not
// the event's own modifiers. These cases check, on a real ScintillaEdit with
// 100 lines, that both ways the app delivers a chord reach Scintilla as the
// chord, and that a following plain End is not read as Ctrl+End:
//   (a) QTest::keyClick, the path editor_driver.h's keyChord uses;
//   (b) a non-spontaneous QApplication::sendEvent, the MacroRecorder playback path.
// Case (b) decides whether SB2 builds KeyChordDispatcher (built only if it fails).
// Both stay as regression cases.
#include "support.h"

#include <ScintillaEdit.h>

#include <QKeyEvent>
#include <QTest>

namespace {

constexpr int kLines = 100;

// "line 1\n...line 100", no trailing newline, so the last line has text and
// line 0's end ("line 1", position 6) is far from the document's end.
QByteArray hundredLines()
{
    QByteArray text;
    for (int i = 1; i <= kLines; ++i) {
        text += "line " + QByteArray::number(i);
        if (i < kLines)
            text += '\n';
    }
    return text;
}

void sendKey(QWidget *target, Qt::Key key, Qt::KeyboardModifiers modifiers)
{
    QKeyEvent press(QEvent::KeyPress, key, modifiers);
    QApplication::sendEvent(target, &press);
    QKeyEvent release(QEvent::KeyRelease, key, modifiers);
    QApplication::sendEvent(target, &release);
}

QByteArray caretReport(ScintillaEdit &edit)
{
    const sptr_t pos = edit.currentPos();
    return "caret pos " + QByteArray::number(qlonglong(pos)) + ", line "
        + QByteArray::number(qlonglong(edit.lineFromPosition(pos))) + " of "
        + QByteArray::number(qlonglong(edit.lineCount())) + ", global modifiers 0x"
        + QByteArray::number(int(QApplication::keyboardModifiers()), 16);
}

} // namespace

class TestS0Probe : public QObject
{
    Q_OBJECT

private:
    // Shown and focused, as an editor tab is; the caret starts at position 0.
    void prepare(ScintillaEdit &edit)
    {
        edit.setText(hundredLines().constData());
        edit.show();
        edit.QWidget::setFocus(); // ScintillaEdit::setFocus(bool) hides it
        QVERIFY(QTest::qWaitForWindowExposed(&edit));
        edit.gotoPos(0);
        QCOMPARE(int(edit.lineCount()), kLines);
    }

    // After the chord: caret at the document's end, on the last line.
    void checkCtrlEnd(ScintillaEdit &edit)
    {
        QVERIFY2(edit.lineFromPosition(edit.currentPos()) == kLines - 1,
                 caretReport(edit).constData());
        QCOMPARE(qlonglong(edit.currentPos()), qlonglong(edit.length()));
    }

    // From position 0, a plain End stops at the end of line 0; read as Ctrl+End
    // it would jump to the document's end.
    void checkPlainEnd(ScintillaEdit &edit)
    {
        QVERIFY2(edit.lineFromPosition(edit.currentPos()) == 0, caretReport(edit).constData());
        QCOMPARE(qlonglong(edit.currentPos()), qlonglong(edit.lineEndPosition(0)));
    }

private slots:
    void keyClickCtrlEndThenPlainEnd()
    {
        ScintillaEdit edit;
        prepare(edit);
        if (QTest::currentTestFailed())
            return;
        QTest::keyClick(&edit, Qt::Key_End, Qt::ControlModifier);
        checkCtrlEnd(edit);
        if (QTest::currentTestFailed())
            return;
        edit.gotoPos(0);
        QTest::keyClick(&edit, Qt::Key_End);
        checkPlainEnd(edit);
    }

    void sendEventCtrlEndThenPlainEnd()
    {
        ScintillaEdit edit;
        prepare(edit);
        if (QTest::currentTestFailed())
            return;
        sendKey(&edit, Qt::Key_End, Qt::ControlModifier);
        checkCtrlEnd(edit);
        if (QTest::currentTestFailed())
            return;
        edit.gotoPos(0);
        sendKey(&edit, Qt::Key_End, Qt::NoModifier);
        checkPlainEnd(edit);
    }
};

PRIMEEDIT_REGRESSION_MAIN(TestS0Probe)

#include "test_s0_probe.moc"
