// S2 editor suite (spec 2026-11-28-scintilla-migration.md, sections 3.5.4,
// 3.5.3, 3.7.1 and 5.5): the Editor on ScintillaEdit. Case 8b is the 5.2 bug
// at Editor level, 9b the long-line view, then one case per behaviour row of
// 3.7.1 and the G-4 facade cases. Scintilla state is read through
// ScintillaEditBase::send, found with qobject_cast so the suite also compiles,
// and fails, against the QPlainTextEdit editor.
#include "test_s2_editor.h"

using namespace EditorIds;
using namespace s2;

// 8b (3.5.4): Ctrl+End reaches the last line of a 60 MiB file.
void TestS2Editor::ctrlEndReachesEndOfLargeFile()
{
    regression::TempDir dir;
    const QString path = dir.filePath("sixty.txt");
    const qint64 lines = 60 * kMiB / 80;
    QByteArray bytes;
    bytes.reserve(lines * 80);
    for (qint64 i = 1; i <= lines; ++i) bytes += numberedLine(i);
    QVERIFY(regression::writeBytes(path, bytes));
    MainWindow mw;
    mw.show();
    Editor *editor = mw.openFile(path);
    QVERIFY(editor);
    keyChord(editor, Qt::Key_End, Qt::ControlModifier);
    // The file ends with LF: the caret is on the empty line after the last.
    QCOMPARE(qint64(editor->currentLine()), lines + 1);
    QCOMPARE(editor->lineText(int(lines)), QString::fromLatin1(numberedLine(lines).chopped(1)));
}

// 9b (3.5.3): tests/100mb.json at Editor level.
void TestS2Editor::longLineJsonEndReachable()
{
    const QString path = QFINDTESTDATA("../100mb.json");
    QVERIFY2(!path.isEmpty(), "tests/100mb.json not found");
    PaintWatch watch;
    qApp->installEventFilter(&watch);
    MainWindow mw;
    mw.show();
    QElapsedTimer timer;
    timer.start();
    Editor *editor = mw.openFile(path);
    QVERIFY(editor);
    QTRY_VERIFY_WITH_TIMEOUT(watch.painted, 20000);
    const qint64 openMs = timer.elapsed();
    qApp->removeEventFilter(&watch);
    QVERIFY(msg(editor, SCI_GETLINECOUNT) > 1);
    timer.restart();
    msg(editor, SCI_DOCUMENTEND);
    const qint64 endMs = timer.elapsed();
    QCOMPARE(msg(editor, SCI_LINEFROMPOSITION, msg(editor, SCI_GETCURRENTPOS)), msg(editor, SCI_GETLINECOUNT) - 1);
    timingCheck("openFile tests/100mb.json to first paint", openMs, 2500);
    timingCheck("SCI_DOCUMENTEND on tests/100mb.json", endMs, 200);
}

// Row 1: typing, undo/redo, select all, paste with line endings converted.
void TestS2Editor::typingUndoRedoPaste()
{
    Fixture f{QString()};
    typeText(f.editor, QStringLiteral("abc"));
    QCOMPARE(f.editor->toPlainText(), QStringLiteral("abc"));
    undo(f.editor);
    QVERIFY(f.editor->toPlainText().size() < 3);
    QCOMPARE(msg(f.editor, SCI_GETPASTECONVERTENDINGS), sptr_t(1));
    QCOMPARE(msg(f.editor, SCI_GETEOLMODE), sptr_t(SC_EOL_LF));
    QGuiApplication::clipboard()->setText(QStringLiteral("x\r\ny"));
    f.editor->setPlainText(QString());
    msg(f.editor, SCI_PASTE);
    QCOMPARE(f.editor->toPlainText(), QStringLiteral("x\ny"));
}

// Row 2: margin 0 numbers the lines and follows the setting.
void TestS2Editor::lineNumberMargin()
{
    Fixture f(QStringLiteral("a\nb\nc"));
    QCOMPARE(msg(f.editor, SCI_GETMARGINTYPEN, MARGIN_LINE_NUMBERS), sptr_t(SC_MARGIN_NUMBER));
    QVERIFY(msg(f.editor, SCI_GETMARGINWIDTHN, MARGIN_LINE_NUMBERS) >= msg(f.editor, SCI_TEXTWIDTH, STYLE_LINENUMBER, sptr_t("9")));
    f.editor->setLineNumbersVisible(false);
    QCOMPARE(msg(f.editor, SCI_GETMARGINWIDTHN, MARGIN_LINE_NUMBERS), sptr_t(0));
}

// Rows 3, 41: bookmarks are markers that move with their lines (C5).
void TestS2Editor::bookmarksAreMarkers()
{
    Fixture f(QStringLiteral("l1\nl2\nl3\nl4"));
    f.editor->toggleBookmark(2);
    QCOMPARE(f.editor->bookmarks(), QSet<int>({2}));
    QVERIFY(hasMarker(f.editor, 2, MARK_BOOKMARK));
    f.editor->goToLine(1);
    f.editor->nextBookmark();
    QCOMPARE(f.editor->currentLine(), 2);
    moveTo(f.editor, 0);
    f.editor->insertText(QStringLiteral("new\n"));
    QCOMPARE(f.editor->bookmarks(), QSet<int>({3}));
    f.editor->setBookmarks({1, 4});
    QCOMPARE(f.editor->bookmarks(), QSet<int>({1, 4}));
    f.editor->goToLine(2);
    f.editor->previousBookmark();
    QCOMPARE(f.editor->currentLine(), 1);
    f.editor->clearBookmarks();
    QVERIFY(f.editor->bookmarks().isEmpty());
    QVERIFY(hasBits(f.editor, SCI_GETMARGINMASKN, MARGIN_BOOKMARKS, MASK_BOOKMARK));
}

// Row 4: a line added to a committed file gets the git "added" marker.
void TestS2Editor::gitGutterMarksAddedLine()
{
    regression::TempDir dir;
    auto git = [&](const QStringList &args) {
        QProcess p;
        p.setWorkingDirectory(dir.path());
        p.start(QStringLiteral("git"), QStringList{"-c", "user.name=t", "-c", "user.email=t@t"} + args);
        return p.waitForFinished(10000) && p.exitCode() == 0;
    };
    const QString path = dir.filePath("g.txt");
    QVERIFY(regression::writeBytes(path, "a\nb\n"));
    QVERIFY(git({"init", "-q"}) && git({"add", "g.txt"}) && git({"commit", "-qm", "c"}));
    Document doc;
    QVERIFY(doc.load(path));
    Editor editor(&doc);
    editor.show();
    moveTo(&editor, editor.textLength());
    typeText(&editor, QStringLiteral("c"));
    keyChord(&editor, Qt::Key_Return);
    QTRY_VERIFY_WITH_TIMEOUT(hasMarker(&editor, 3, MARK_GIT_ADDED), 8000);
    QVERIFY(hasBits(&editor, SCI_GETMARGINMASKN, MARGIN_GIT, MASK_GIT));
}

// Row 5: lexer folding in margin 3 (C4: the closing brace folds too).
void TestS2Editor::lexerFolding()
{
    Fixture f(QStringLiteral("int f() {\n  a();\n}\nint g() {\n  b();\n}\n"), QStringLiteral("cpp"));
    QVERIFY(hasBits(f.editor, SCI_GETMARGINMASKN, MARGIN_FOLD, SC_MASK_FOLDERS));
    QVERIFY(msg(f.editor, SCI_GETMARGINWIDTHN, MARGIN_FOLD) >= FOLD_MARGIN_WIDTH);
    QVERIFY(f.editor->isFoldableLine(0));
    QVERIFY(!f.editor->isFoldableLine(1));
    f.editor->foldAt(0);
    QVERIFY(f.editor->isFoldedLine(0));
    QVERIFY(!f.editor->isLineVisible(2) && !f.editor->isLineVisible(3));
    QCOMPARE(f.editor->foldedRegions(), QList<int>({0}));
    f.editor->foldAll();
    QCOMPARE(f.editor->foldedRegions(), QList<int>({0, 3}));
    f.editor->toggleFoldAt(3);
    QCOMPARE(f.editor->foldedRegions(), QList<int>({0}));
    f.editor->unfoldAll();
    QVERIFY(f.editor->foldedRegions().isEmpty());
    // A click in the fold margin folds, as SCN_MARGINCLICK does.
    const int foldX = int(msg(f.editor, SCI_GETMARGINWIDTHN, 0) + msg(f.editor, SCI_GETMARGINWIDTHN, 1)
                          + msg(f.editor, SCI_GETMARGINWIDTHN, 2) + msg(f.editor, SCI_GETMARGINWIDTHN, 3) / 2);
    QTest::mouseClick(f.editor->viewport(), Qt::LeftButton, Qt::NoModifier, QPoint(foldX, pointAt(f.editor, 0).y()));
    QVERIFY(f.editor->isFoldedLine(0));
    QCOMPARE(msg(f.editor, SCI_MARKERSYMBOLDEFINED, SC_MARKNUM_FOLDER), sptr_t(SC_MARK_ARROW));
}

// Rows 6, 7: word wrap; tab width, tabs or spaces, Tab and Shift+Tab.
void TestS2Editor::wrapAndTabs()
{
    Fixture f(QStringLiteral("x"));
    f.editor->setWordWrapEnabled(true);
    QCOMPARE(msg(f.editor, SCI_GETWRAPMODE), sptr_t(SC_WRAP_WORD));
    QVERIFY(f.editor->wordWrapEnabled());
    f.editor->setTabWidth(4);
    f.editor->setInsertSpaces(true);
    QCOMPARE(msg(f.editor, SCI_GETTABWIDTH), sptr_t(4));
    QCOMPARE(msg(f.editor, SCI_GETUSETABS), sptr_t(0));
    moveTo(f.editor, 0);
    keyChord(f.editor, Qt::Key_Tab);
    QCOMPARE(f.editor->toPlainText(), QStringLiteral("    x"));
    keyChord(f.editor, Qt::Key_Backtab, Qt::ShiftModifier);
    QCOMPARE(f.editor->toPlainText(), QStringLiteral("x"));
    f.editor->setInsertSpaces(false);
    QCOMPARE(msg(f.editor, SCI_GETUSETABS), sptr_t(1));
}

// Umar F1: View > Word Wrap reaches every editor, but a LargeFile view (up to
// 2^31 UTF-16 units) is never wrapped, whatever the request.
void TestS2Editor::wordWrapLeavesLargeViewUnwrapped()
{
    regression::TempDir dir;
    const QString path = dir.filePath("large.txt");
    QByteArray bytes;
    for (int i = 1; i <= 100; ++i) bytes += numberedLine(i);
    QVERIFY(regression::writeBytes(path, bytes));
    Document::setSizeThresholdsForTest(1024, 4096);
    Document doc;
    const bool loaded = doc.load(path);
    Document::setSizeThresholdsForTest(Document::MEDIUM_FILE_THRESHOLD, Document::LARGE_FILE_THRESHOLD);
    QVERIFY(loaded);
    QCOMPARE(doc.viewKind(), ViewKind::LargeView);
    Editor editor(&doc);
    editor.show();
    editor.setWordWrapEnabled(true);
    QCOMPARE(msg(&editor, SCI_GETWRAPMODE), sptr_t(SC_WRAP_NONE));
    QVERIFY(!editor.wordWrapEnabled());
}

// Row 8: zoom through the setters and Ctrl+wheel.
void TestS2Editor::zoom()
{
    Fixture f(QStringLiteral("x"));
    f.editor->zoomIn();
    QCOMPARE(msg(f.editor, SCI_GETZOOM), sptr_t(1));
    f.editor->zoomOut(2);
    QCOMPARE(msg(f.editor, SCI_GETZOOM), sptr_t(-1));
    f.editor->resetZoom();
    QCOMPARE(msg(f.editor, SCI_GETZOOM), sptr_t(0));
    QWheelEvent wheel(QPointF(10, 10), f.editor->mapToGlobal(QPoint(10, 10)), QPoint(), QPoint(0, 120),
                      Qt::NoButton, Qt::ControlModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(f.editor->viewport(), &wheel);
    QCOMPARE(msg(f.editor, SCI_GETZOOM), sptr_t(1));
}

// Rows 9, 10: Go to Line centres; line and logical UTF-16 column.
void TestS2Editor::goToLineAndColumn()
{
    QString text;
    for (int i = 1; i <= 300; ++i) text += QStringLiteral("line %1\n").arg(i);
    Fixture f(text + QStringLiteral("ab\U0001F600x"));
    f.editor->goToLine(150);
    QCOMPARE(f.editor->currentLine(), 150);
    const int first = f.editor->firstVisibleLine();
    QVERIFY2(first > 100 && first < 149, qPrintable(QString::number(first)));
    moveTo(f.editor, f.editor->textLength());
    QCOMPARE(f.editor->currentLine(), 301);
    QCOMPARE(f.editor->currentColumn(), 6);  // a, b, two units, x, + 1
}

// Row 11: find with wrap both ways, case and whole word.
void TestS2Editor::findWrapsBothWays()
{
    Fixture f(QStringLiteral("foo Foo foobar foo"));
    QVERIFY(f.editor->findNext(QStringLiteral("foo"), QTextDocument::FindCaseSensitively | QTextDocument::FindWholeWords));
    QCOMPARE(f.editor->selectionRange(), qMakePair(0, 3));
    QVERIFY(f.editor->findNext(QStringLiteral("foo"), QTextDocument::FindCaseSensitively | QTextDocument::FindWholeWords));
    QCOMPARE(f.editor->selectionRange(), qMakePair(15, 18));
    QVERIFY(f.editor->findNext(QStringLiteral("foo"), QTextDocument::FindCaseSensitively | QTextDocument::FindWholeWords));
    QCOMPARE(f.editor->selectionRange(), qMakePair(0, 3));
    moveTo(f.editor, 0);
    QVERIFY(f.editor->findPrevious(QStringLiteral("foo")));
    QCOMPARE(f.editor->selectionRange(), qMakePair(15, 18));  // wrapped to the last match
    QCOMPARE(f.editor->replaceAll(QStringLiteral("foo"), QStringLiteral("x")), 4);
    QCOMPARE(f.editor->toPlainText(), QStringLiteral("x x xbar x"));
    undo(f.editor);
    QCOMPARE(f.editor->toPlainText(), QStringLiteral("foo Foo foobar foo"));
}

// Rows 12, 13: Mark All within a range; selected text uses LF (C2).
void TestS2Editor::markAllAndSelectedText()
{
    Fixture f(QStringLiteral("a a\na a"));
    f.editor->markAll(QStringLiteral("a"), SearchEngine::Options(), 0, 3);
    QCOMPARE(f.editor->markCount(), 2);
    QVERIFY(hasIndicator(f.editor, 2, IND_FIND_MARK));
    QVERIFY(!hasIndicator(f.editor, 4, IND_FIND_MARK));
    f.editor->clearMarks();
    QCOMPARE(f.editor->markCount(), 0);
    QVERIFY(!hasIndicator(f.editor, 2, IND_FIND_MARK));
    selectRange(f.editor, 2, 5);
    QCOMPARE(f.editor->selectedText(), QStringLiteral("a\na"));
    f.editor->replaceSelection(QStringLiteral("X"));
    QCOMPARE(f.editor->toPlainText(), QStringLiteral("a X a"));
}

PRIMEEDIT_REGRESSION_MAIN(TestS2Editor)
