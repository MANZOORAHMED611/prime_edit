// S2 editor suite, second half: section 3.7.1 rows 14-44 and the G-4 cases.
// The fixtures and helpers are in test_s2_editor.h.
#include "test_s2_editor.h"

using namespace EditorIds;
using namespace s2;

// Rows 14, 15: rectangular selection, typing and pasting in columns, the
// Column Editor, Escape.
void TestS2Editor::columnSelectionAndEditor()
{
    Fixture f(QStringLiteral("ab\ncd\nef"));
    QVERIFY(hasBits(f.editor, SCI_GETVIRTUALSPACEOPTIONS, 0, SCVS_RECTANGULARSELECTION));
    QCOMPARE(msg(f.editor, SCI_GETMULTIPASTE), sptr_t(SC_MULTIPASTE_EACH));
    moveTo(f.editor, 0);
    keyChord(f.editor, Qt::Key_Down, Qt::AltModifier | Qt::ShiftModifier);
    keyChord(f.editor, Qt::Key_Down, Qt::AltModifier | Qt::ShiftModifier);
    QVERIFY(f.editor->isColumnSelectionActive());
    typeText(f.editor, QStringLiteral("-"));
    QCOMPARE(f.editor->toPlainText(), QStringLiteral("-ab\n-cd\n-ef"));
    f.editor->setPlainText(QStringLiteral("a\nb\nc"));
    moveTo(f.editor, 0);
    keyChord(f.editor, Qt::Key_Down, Qt::AltModifier | Qt::ShiftModifier);
    keyChord(f.editor, Qt::Key_Down, Qt::AltModifier | Qt::ShiftModifier);
    f.editor->insertNumbersAtColumn(1, 1, false);
    QCOMPARE(f.editor->toPlainText(), QStringLiteral("1a\n2b\n3c"));
    undo(f.editor);
    QCOMPARE(f.editor->toPlainText(), QStringLiteral("a\nb\nc"));
    keyChord(f.editor, Qt::Key_Down, Qt::AltModifier | Qt::ShiftModifier);
    QGuiApplication::clipboard()->setText(QStringLiteral("X\nY"));
    f.editor->pasteAtColumn();
    QCOMPARE(f.editor->toPlainText(), QStringLiteral("Xa\nYb\nc"));
    keyChord(f.editor, Qt::Key_Escape);
    QVERIFY(!f.editor->isColumnSelectionActive());
    // Alt+drag makes a rectangle, one selection per row; Delete clears it.
    f.editor->setPlainText(QStringLiteral("abc\ndef\nghi"));
    QTest::mousePress(f.editor->viewport(), Qt::LeftButton, Qt::AltModifier, pointAt(f.editor, 1));
    for (int step = 0; step < 10; ++step) {  // Scintilla paces drag updates
        const QPointF at = pointAt(f.editor, 10) + QPoint(step % 2, 0);
        QMouseEvent move(QEvent::MouseMove, at, f.editor->viewport()->mapToGlobal(at), Qt::NoButton,
                         Qt::LeftButton, Qt::AltModifier);
        QApplication::sendEvent(f.editor->viewport(), &move);
    }
    QTest::mouseRelease(f.editor->viewport(), Qt::LeftButton, Qt::AltModifier, pointAt(f.editor, 10));
    QVERIFY(f.editor->isColumnSelectionActive());
    QCOMPARE(int(msg(f.editor, SCI_GETSELECTIONS)), 3);
    keyChord(f.editor, Qt::Key_Delete);
    QCOMPARE(f.editor->toPlainText(), QStringLiteral("ac\ndf\ngi"));
}

// Row 16: Alt+click adds a caret; Ctrl+D, Ctrl+Shift+L; typing at every
// caret; Escape keeps the main one.
void TestS2Editor::multiCursor()
{
    Fixture f(QStringLiteral("foo x foo y foo"));
    selectRange(f.editor, 0, 3);
    keyChord(f.editor, Qt::Key_D, Qt::ControlModifier);
    QCOMPARE(int(msg(f.editor, SCI_GETSELECTIONS)), 2);
    keyChord(f.editor, Qt::Key_L, Qt::ControlModifier | Qt::ShiftModifier);
    QCOMPARE(int(msg(f.editor, SCI_GETSELECTIONS)), 3);
    QVERIFY(f.editor->hasMultipleCursors());
    typeText(f.editor, QStringLiteral("z"));
    QCOMPARE(f.editor->toPlainText(), QStringLiteral("z x z y z"));
    keyChord(f.editor, Qt::Key_Escape);
    QVERIFY(!f.editor->hasMultipleCursors());
    moveTo(f.editor, 0);
    QTest::mouseClick(f.editor->viewport(), Qt::LeftButton, Qt::AltModifier, pointAt(f.editor, 4));
    QCOMPARE(int(msg(f.editor, SCI_GETSELECTIONS)), 2);
    typeText(f.editor, QStringLiteral("q"));
    QCOMPARE(f.editor->toPlainText(), QStringLiteral("qz x qz y z"));
}

// Rows 18, 19: diagnostics are squiggle indicators with a dwell call tip;
// the completion popup opens at the caret.
void TestS2Editor::diagnosticsAndCompletion()
{
    Fixture f(QStringLiteral("foobar fo"), QStringLiteral("cpp"));
    f.editor->setDiagnostics({Diagnostic{0, 0, 0, 3, QStringLiteral("boom"), 1}});
    QVERIFY(hasIndicator(f.editor, 1, IND_DIAG_ERROR));
    QCOMPARE(msg(f.editor, SCI_INDICGETSTYLE, IND_DIAG_ERROR), sptr_t(INDIC_SQUIGGLE));
    const QPoint p = pointAt(f.editor, 1);
    if (ScintillaEditBase *s = sci(f.editor)) emit s->dwellStart(p.x(), p.y());
    QCOMPARE(msg(f.editor, SCI_CALLTIPACTIVE), sptr_t(1));
    moveTo(f.editor, f.editor->textLength());
    typeText(f.editor, QStringLiteral("o"));
    auto popup = [&]() { return f.editor->findChild<CompletionPopup *>(); };
    QTRY_VERIFY_WITH_TIMEOUT(popup() && popup()->isVisible(), 3000);
    const QRect caret = f.editor->caretRect();
    QCOMPARE(popup()->pos().x(), f.editor->viewport()->mapToGlobal(caret.bottomLeft()).x());
}

// Row 21: Ctrl+click puts the caret at the click (then asks LSP).
void TestS2Editor::ctrlClickMovesCaret()
{
    Fixture f(QStringLiteral("alpha beta"));
    QTest::mouseClick(f.editor->viewport(), Qt::LeftButton, Qt::ControlModifier, pointAt(f.editor, 7));
    QCOMPARE(f.editor->cursorPosition(), 7);
}

// Rows 24, 25: line operations and transforms, one undo step each.
void TestS2Editor::lineOperationsAndTransforms()
{
    Fixture f(QStringLiteral("b\na\nb"), QStringLiteral("cpp"));
    f.editor->goToLine(1);
    f.editor->duplicateLine();
    QCOMPARE(f.editor->toPlainText(), QStringLiteral("b\nb\na\nb"));
    f.editor->deleteLine();
    QCOMPARE(f.editor->toPlainText(), QStringLiteral("b\na\nb"));
    f.editor->goToLine(2);
    f.editor->moveLineUp();
    QCOMPARE(f.editor->toPlainText(), QStringLiteral("a\nb\nb"));
    f.editor->moveLineDown();
    QCOMPARE(f.editor->toPlainText(), QStringLiteral("b\na\nb"));
    f.editor->toggleComment();
    QCOMPARE(f.editor->toPlainText(), QStringLiteral("b\n// a\nb"));
    undo(f.editor);
    selectRange(f.editor, 0, f.editor->textLength());
    f.editor->removeDuplicateLines();
    QCOMPARE(f.editor->toPlainText(), QStringLiteral("b\na"));
    selectRange(f.editor, 0, f.editor->textLength());
    f.editor->toUpperCase();
    QCOMPARE(f.editor->toPlainText(), QStringLiteral("B\nA"));
    undo(f.editor);
    QCOMPARE(f.editor->toPlainText(), QStringLiteral("b\na"));
    f.editor->replaceRange(0, 1, QStringLiteral("\U0001F600"), true);
    QCOMPARE(f.editor->textInRange(0, 2), QStringLiteral("\U0001F600"));
    QCOMPARE(f.editor->selectionRange(), qMakePair(0, 2));
}

// Row 26 and C3: whitespace, EOL marker naming the document's ending,
// indent guides.
void TestS2Editor::whitespaceEolIndentGuides()
{
    Fixture f(QStringLiteral(" a\n"));
    f.doc.setLineEnding(Document::Windows);
    f.editor->setShowWhitespace(true);
    QCOMPARE(msg(f.editor, SCI_GETVIEWWS), sptr_t(SCWS_VISIBLEALWAYS));
    f.editor->setShowEOL(true);
    QCOMPARE(msg(f.editor, SCI_GETVIEWEOL), sptr_t(1));
    char repr[16] = {};
    if (ScintillaEditBase *s = sci(f.editor)) s->send(SCI_GETREPRESENTATION, uptr_t("\n"), sptr_t(repr));
    QCOMPARE(QByteArray(repr), QByteArray("CRLF"));
    f.editor->setShowIndentGuide(true);
    QCOMPARE(msg(f.editor, SCI_GETINDENTATIONGUIDES), sptr_t(SC_IV_LOOKBOTH));
}

// Rows 27, 28, 30: auto-close, skip-over, pair delete, not in strings;
// matching bracket jump; auto-indent.
void TestS2Editor::bracketsAndIndent()
{
    Fixture f{QString()};
    typeText(f.editor, QStringLiteral("("));
    QCOMPARE(f.editor->toPlainText(), QStringLiteral("()"));
    QCOMPARE(f.editor->cursorPosition(), 1);
    typeText(f.editor, QStringLiteral(")"));
    QCOMPARE(f.editor->toPlainText(), QStringLiteral("()"));
    moveTo(f.editor, 1);
    keyChord(f.editor, Qt::Key_Backspace);
    QCOMPARE(f.editor->toPlainText(), QString());
    typeText(f.editor, QStringLiteral("\"a"));
    typeText(f.editor, QStringLiteral("'"));
    QCOMPARE(f.editor->toPlainText(), QStringLiteral("\"a'\""));
    f.editor->setPlainText(QStringLiteral("(a(b)c)"));
    moveTo(f.editor, 0);
    f.editor->jumpToMatchingBracket();
    QCOMPARE(f.editor->cursorPosition(), 7);
    f.editor->setPlainText(QStringLiteral("    foo"));
    moveTo(f.editor, 7);
    keyChord(f.editor, Qt::Key_Return);
    QCOMPARE(f.editor->toPlainText(), QStringLiteral("    foo\n    "));
    QCOMPARE(f.editor->cursorPosition(), 12);
}

// Row 31: a snippet expands on Tab.
void TestS2Editor::snippetExpandsOnTab()
{
    Fixture f{QString(), QStringLiteral("python")};
    typeText(f.editor, QStringLiteral("for"));
    keyChord(f.editor, Qt::Key_Tab);
    QVERIFY2(f.editor->toPlainText().startsWith(QStringLiteral("for item in iterable:")), qPrintable(f.editor->toPlainText()));
}

// Row 32 / case 6: macro playback by sendEvent reaches Scintilla.
void TestS2Editor::macroPlayback()
{
    Fixture f(QStringLiteral("a\nb"));
    f.editor->setFocus();
    MacroRecorder::instance().clear();
    MacroRecorder::instance().startRecording();
    keyChord(f.editor, Qt::Key_End, Qt::ControlModifier);
    typeText(f.editor, QStringLiteral("x"));
    MacroRecorder::instance().stopRecording();
    QCOMPARE(f.editor->toPlainText(), QStringLiteral("a\nbx"));
    f.editor->setPlainText(QStringLiteral("c\nd"));
    MacroRecorder::instance().playback(f.editor);
    QCOMPARE(f.editor->toPlainText(), QStringLiteral("c\ndx"));
    MacroRecorder::instance().clear();
}

// Row 33: a read-only document refuses typing and still navigates.
void TestS2Editor::readOnlyNavigates()
{
    Fixture f(QStringLiteral("a\nb"));
    f.doc.setReadOnly(true);
    QVERIFY(f.editor->isReadOnly());
    typeText(f.editor, QStringLiteral("z"));
    QCOMPARE(f.editor->toPlainText(), QStringLiteral("a\nb"));
    keyChord(f.editor, Qt::Key_End, Qt::ControlModifier);
    QCOMPARE(f.editor->currentLine(), 2);
    keyChord(f.editor, Qt::Key_Home, Qt::ShiftModifier);
    QCOMPARE(f.editor->selectedText(), QStringLiteral("b"));
}

// Row 38: a dropped file opens in the window; dropped text is inserted.
void TestS2Editor::dropFileAndText()
{
    regression::TempDir dir;
    const QString path = dir.filePath("dropped.txt");
    QVERIFY(regression::writeBytes(path, "dropped\n"));
    MainWindow mw;
    mw.show();
    Editor *editor = mw.currentEditor();
    QVERIFY(editor);
    auto *urls = new QMimeData;
    urls->setUrls({QUrl::fromLocalFile(path)});
    dropMime(editor, urls, QPoint(30, 10));
    auto opened = [&]() {
        for (Editor *e : mw.allEditors()) {
            if (e->document()->filePath() == path) return true;
        }
        return false;
    };
    QTRY_VERIFY2(opened(), "a file dropped on the editor did not open");
    delete urls;
    editor = mw.currentEditor();
    editor->setPlainText(QString());
    auto *text = new QMimeData;
    text->setText(QStringLiteral("zz"));
    dropMime(editor, text, pointAt(editor, 0));
    QVERIFY2(editor->toPlainText().contains(QStringLiteral("zz")), qPrintable(editor->toPlainText()));
    delete text;
}

// Rows 39, 40, 42, 43, 44: the npp-qw1 members, positions in UTF-16.
void TestS2Editor::nppMembers()
{
    Fixture f(QStringLiteral("\U0001F600ab\nfoo (x(y)z)\nend"));
    f.editor->goToLineColumn(1, 4);  // after the emoji's two units and 'a'
    QCOMPARE(f.editor->cursorPosition(), 3);
    f.editor->goToLineColumn(1, 99);
    QCOMPARE(f.editor->cursorPosition(), 4);
    f.editor->goToPosition(6);
    QCOMPARE(f.editor->currentLine(), 2);
    QCOMPARE(f.editor->selectWordIfNoSelection(), QStringLiteral("foo"));
    moveTo(f.editor, 9);
    QVERIFY(f.editor->selectBetweenMatchingBraces());
    QCOMPARE(f.editor->selectedText(), QStringLiteral("(x(y)z)"));
    f.editor->goToLine(3);
    f.editor->insertBlankLine(true);
    QCOMPARE(f.editor->lineText(3), QString());
    QCOMPARE(f.editor->currentLine(), 3);
    f.editor->setLanguage(QStringLiteral("C++"));
    QCOMPARE(f.editor->commentSyntax().line, QStringLiteral("//"));
    f.editor->setLanguage(QStringLiteral("Python"));
    QCOMPARE(f.editor->commentSyntax().line, QStringLiteral("#"));
}

// G-4: textLength, lineFromPosition/positionFromLine, wordUnderCursor,
// and setEditorText's contract (§4.3).
void TestS2Editor::facadePositions()
{
    Fixture f(QStringLiteral("x"));
    setEditorText(f.editor, QStringLiteral("\U0001F600 word\nnext\n"));
    QVERIFY(!f.editor->canUndo());
    QCOMPARE(f.editor->cursorPosition(), 0);
    QVERIFY(!contentModified(f.editor));
    QCOMPARE(f.editor->textLength(), 13);
    QCOMPARE(f.editor->lineFromPosition(9), 2);
    QCOMPARE(f.editor->positionFromLine(2), 8);
    QCOMPARE(f.editor->lineLength(1), 7);
    moveTo(f.editor, 4);
    QCOMPARE(f.editor->wordUnderCursor(), QStringLiteral("word"));
}

// G-4 and 12: printing through SCI_FORMATRANGEFULL spreads over pages.
void TestS2Editor::printSmokeToPdf()
{
    regression::TempDir dir;
    QString text;
    for (int i = 1; i <= 400; ++i) text += QStringLiteral("printed line %1\n").arg(i);
    Fixture f(text, QStringLiteral("cpp"));
    // PDF only, and no CUPS server: the test must not reach the machine's
    // printers, and libcups leaks a PPD cache when it does (LeakSanitizer).
    qputenv("CUPS_SERVER", "/nonexistent/primeedit-test-cups.sock");
    QPrinter printer(QPrinterInfo(), QPrinter::HighResolution);
    printer.setOutputFormat(QPrinter::PdfFormat);
    printer.setOutputFileName(dir.filePath("out.pdf"));
    f.editor->printPages(&printer);
    const QByteArray pdf = regression::readBytes(dir.filePath("out.pdf"));
    QVERIFY(pdf.startsWith("%PDF"));
    const int pages = int(pdf.count("/Type /Page\n") + pdf.count("/Type /Page\r") + pdf.count("/Type /Page "));
    QVERIFY2(pages >= 5, qPrintable(QStringLiteral("%1 pages").arg(pages)));
}
