// S4 views suite (spec 2026-11-28-scintilla-migration.md, sections 3.8.3,
// 3.8.5, 3.8.8 and 5.5), first half: the minimap as a second Scintilla view
// of the buffer, Move to Other View, and the status bar (G-4). The second half
// is test_s4_views_mw.cpp.
#include "test_s4_views.h"

#include "ui/editorids.h"

using namespace s4;

// 3.8.3: the minimap is a ScintillaEdit on the editor's own Scintilla
// document, so an edit shows in it with no copy of the text.
void TestS4Views::minimapSharesTheBuffer()
{
    MainWindow mw;
    QVERIFY(showActive(mw));
    QDockWidget *dock = dockTitled(mw, QStringLiteral("Document Map"));
    QVERIFY(dock);
    dock->show();
    mw.newFile();
    Editor *editor = mw.currentEditor();
    QVERIFY(editor);
    DocumentMapWidget *map = documentMap(mw);
    QVERIFY(map);
    QVERIFY2(sci(map), "the document map is not a Scintilla view");
    QCOMPARE(msg(map, SCI_GETDOCPOINTER), msg(editor, SCI_GETDOCPOINTER));
    typeText(editor, QStringLiteral("shared text"));
    QCOMPARE(msg(map, SCI_GETLENGTH), sptr_t(11));
    QCOMPARE(msg(map, SCI_GETZOOM), sptr_t(-10));
    QCOMPARE(map->focusPolicy(), Qt::NoFocus);
}

// 3.8.3: read-only is document-wide (3.2), so the minimap never sets it: an
// editable document stays editable, a read-only one stays read-only, and keys
// sent to the map change nothing.
void TestS4Views::minimapNeverSetsReadOnlyAndIgnoresKeys()
{
    HookGuard guard;
    regression::TempDir dir;
    const QString small = dir.filePath("small.txt");
    const QString big = dir.filePath("big.log");
    QVERIFY(regression::writeBytes(small, "abc\n"));
    QVERIFY(regression::writeBytes(big, numberedLines(400)));
    MainWindow mw;
    QVERIFY(showActive(mw));
    dockTitled(mw, QStringLiteral("Document Map"))->show();
    Editor *editor = mw.openFile(small);
    QVERIFY(editor);
    DocumentMapWidget *map = documentMap(mw);
    QVERIFY2(sci(map), "the document map is not a Scintilla view");
    QVERIFY(!editor->isReadOnly());
    QCOMPARE(msg(map, SCI_GETREADONLY), sptr_t(0));
    typeText(editor, QStringLiteral("x"));
    QVERIFY(editor->document()->isModified());
    const QString before = editor->toPlainText();
    QTest::keyClicks(map, QStringLiteral("zz"));
    QTest::keyClick(map, Qt::Key_Delete);
    QCOMPARE(editor->toPlainText(), before);

    Document::setSizeThresholdsForTest(1024, 4096);
    Editor *large = mw.openFile(big);
    QVERIFY(large);
    QCOMPARE(large->document()->viewKind(), ViewKind::LargeView);
    mw.tabWidget()->setCurrentWidget(editor);
    QVERIFY(large->document()->isReadOnly());
    QVERIFY(!editor->isReadOnly());
}

// 3.8.3: clicking or dragging on the minimap scrolls the main editor.
void TestS4Views::minimapClickScrollsTheEditor()
{
    regression::TempDir dir;
    const QString path = dir.filePath("long.txt");
    QVERIFY(regression::writeBytes(path, numberedLines(3000)));
    MainWindow mw;
    QVERIFY(showActive(mw));
    dockTitled(mw, QStringLiteral("Document Map"))->show();
    Editor *editor = mw.openFile(path);
    QVERIFY(editor);
    DocumentMapWidget *map = documentMap(mw);
    QVERIFY2(sci(map), "the document map is not a Scintilla view");
    QTRY_VERIFY(map->isVisible() && map->height() > 50);
    QCOMPARE(editor->firstVisibleLine(), 0);
    QWidget *surface = clickSurface(map);
    const int x = surface->width() / 2;
    QTest::mouseClick(surface, Qt::LeftButton, Qt::NoModifier, QPoint(x, surface->height() - 3));
    QTRY_VERIFY(editor->firstVisibleLine() > 0);

    QMouseEvent press(QEvent::MouseButtonPress, QPointF(x, surface->height() - 3), surface->mapToGlobal(QPointF(x, surface->height() - 3)),
                      Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent move(QEvent::MouseMove, QPointF(x, 2), surface->mapToGlobal(QPointF(x, 2)),
                     Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent release(QEvent::MouseButtonRelease, QPointF(x, 2), surface->mapToGlobal(QPointF(x, 2)),
                        Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(surface, &press);
    QApplication::sendEvent(surface, &move);
    QApplication::sendEvent(surface, &release);
    QTRY_COMPARE(editor->firstVisibleLine(), 0);
    QCOMPARE(editor->document()->isModified(), false);
}

// 3.8.3: the minimap re-attaches on a tab change and when a reload replaces
// the buffer (bufferReplaced).
void TestS4Views::minimapFollowsTabsAndReloads()
{
    regression::TempDir dir;
    const QString a = dir.filePath("a.txt");
    const QString b = dir.filePath("b.txt");
    QVERIFY(regression::writeBytes(a, "alpha\n"));
    QVERIFY(regression::writeBytes(b, "bravo bravo\n"));
    MainWindow mw;
    QVERIFY(showActive(mw));
    dockTitled(mw, QStringLiteral("Document Map"))->show();
    Editor *editorA = mw.openFile(a);
    Editor *editorB = mw.openFile(b);
    QVERIFY(editorA && editorB);
    DocumentMapWidget *map = documentMap(mw);
    QVERIFY2(sci(map), "the document map is not a Scintilla view");
    QCOMPARE(msg(map, SCI_GETDOCPOINTER), msg(editorB, SCI_GETDOCPOINTER));
    mw.tabWidget()->setCurrentWidget(editorA);
    QCOMPARE(msg(map, SCI_GETDOCPOINTER), msg(editorA, SCI_GETDOCPOINTER));

    const sptr_t oldDoc = msg(editorA, SCI_GETDOCPOINTER);
    QVERIFY(regression::writeBytes(a, "alpha, reloaded from disk\n"));
    QVERIFY(editorA->document()->load(a));
    QVERIFY(msg(editorA, SCI_GETDOCPOINTER) != oldDoc);
    QCOMPARE(msg(map, SCI_GETDOCPOINTER), msg(editorA, SCI_GETDOCPOINTER));
    QCOMPARE(msg(map, SCI_GETLENGTH), sptr_t(26));
}

// 3.8.5, C6: undo survives Move to Other View, because the buffer and its
// history belong to the Document.
void TestS4Views::moveToOtherViewKeepsUndo()
{
    MainWindow mw;
    QVERIFY(showActive(mw));
    mw.newFile();
    Editor *editor = mw.currentEditor();
    QVERIFY(editor);
    Document *doc = editor->document();
    typeText(editor, QStringLiteral("abc"));
    QVERIFY(QMetaObject::invokeMethod(&mw, "moveToOtherView", Qt::DirectConnection));
    TabWidget *pane2 = secondPane(mw);
    QVERIFY(pane2);
    auto *moved = qobject_cast<Editor *>(pane2->currentWidget());
    QVERIFY(moved);
    QCOMPARE(moved->document(), doc);
    QCOMPARE(moved->toPlainText(), QStringLiteral("abc"));
    QVERIFY(moved->canUndo());
    undo(moved);
    QVERIFY(moved->toPlainText().size() < 3);
}

// Case 9 (R1-3, 3.3 D1) and the SB2 gate's deviation 1: type, move, undo reads
// clean; save, move, undo keeps the history; a second view of a modified
// document applies no SyncTarget; a second view of a clean document leaves the
// first view's history alone.
void TestS4Views::moveThenUndoReadsClean()
{
    regression::TempDir dir;
    const QString path = dir.filePath("note.txt");
    QVERIFY(regression::writeBytes(path, "base\n"));
    {
        MainWindow mw;
        QVERIFY(showActive(mw));
        Editor *editor = mw.openFile(path);
        QVERIFY(editor);
        Document *doc = editor->document();
        keyChord(editor, Qt::Key_End, Qt::ControlModifier);
        typeText(editor, QStringLiteral("x"));
        QVERIFY(doc->isModified());
        QVERIFY(QMetaObject::invokeMethod(&mw, "moveToOtherView", Qt::DirectConnection));
        // The only tab: the emptied view closes again (D1, as Notepad++).
        Editor *moved = mw.currentEditor();
        QVERIFY(moved);
        undo(moved);
        QCOMPARE(moved->toPlainText(), QStringLiteral("base\n"));
        QVERIFY2(!doc->isModified(), "type, move, undo did not read clean");

        typeText(moved, QStringLiteral("y"));
        mw.saveFile();
        QVERIFY(!doc->isModified());
        QVERIFY(QMetaObject::invokeMethod(&mw, "moveToOtherView", Qt::DirectConnection));
        auto *back = qobject_cast<Editor *>(mw.tabWidget()->currentWidget());
        QVERIFY(back);
        QVERIFY2(back->canUndo(), "save, move lost the undo history");
        undo(back);
        QVERIFY(!back->toPlainText().contains(QLatin1Char('y')));
        QVERIFY(doc->isModified());
    }
    Document doc;
    doc.setText(QStringLiteral("base"));
    doc.setModified(false);
    Editor first(&doc);
    typeText(&first, QStringLiteral("x"));
    QVERIFY(doc.isModified());
    auto *second = new Editor(&doc);
    QVERIFY2(second->canUndo(), "a second view emptied the history");
    undo(second);
    QVERIFY2(!doc.isModified(), "the second view's constructor applied a SyncTarget");
    delete second;

    typeText(&first, QStringLiteral("z"));
    doc.setModified(false);  // as a save leaves it
    Editor third(&doc);
    QVERIFY2(first.canUndo(), "a second view of a clean document emptied the history");
}

// 3.8.8 / R1-9: the status-bar column counts UTF-16 units, 1-based.
void TestS4Views::statusBarColumnIsUtf16()
{
    MainWindow mw;
    QVERIFY(showActive(mw));
    mw.newFile();
    Editor *editor = mw.currentEditor();
    QVERIFY(editor);
    setEditorText(editor, QStringLiteral("\U0001F600ab"));
    moveTo(editor, 4);
    QTRY_VERIFY2(statusLabel(mw, QStringLiteral("Col :")).contains(QStringLiteral("Col : 5 ")),
                 qPrintable(statusLabel(mw, QStringLiteral("Col :"))));
    QVERIFY(statusLabel(mw, QStringLiteral("Col :")).contains(QStringLiteral("Pos : 4")));
}

// G-4: the status bar's length and line count, read through textLength() and
// lineCount(). Length is the UTF-16 length of the text, nothing added.
void TestS4Views::statusBarLengthAndLines()
{
    MainWindow mw;
    QVERIFY(showActive(mw));
    mw.newFile();
    Editor *editor = mw.currentEditor();
    QVERIFY(editor);
    setEditorText(editor, QStringLiteral("a\U0001F600\nb"));
    moveTo(editor, 2);
    QTRY_COMPARE(statusLabel(mw, QStringLiteral("Length :")), QStringLiteral("Length : 5    Lines : 2"));
    keyChord(editor, Qt::Key_End, Qt::ControlModifier);
    keyChord(editor, Qt::Key_Return);
    typeText(editor, QStringLiteral("c"));
    QTRY_COMPARE(statusLabel(mw, QStringLiteral("Length :")), QStringLiteral("Length : 7    Lines : 3"));
}

// G-4: a click in the bookmark margin toggles a bookmark; a click in the fold
// margin folds the block.
void TestS4Views::gutterClicksToggleBookmarkAndFold()
{
    using namespace EditorIds;
    regression::TempDir dir;
    const QString path = dir.filePath("main.cpp");
    QVERIFY(regression::writeBytes(path, "int main()\n{\n    return 0;\n}\n"));
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *editor = mw.openFile(path);
    QVERIFY(editor);
    QVERIFY2(sci(editor), "the editor is not a Scintilla view");
    msg(editor, SCI_COLOURISE, 0, -1);
    auto marginX = [editor](int margin) {
        int x = 0;
        for (int m = 0; m < margin; ++m) x += int(msg(editor, SCI_GETMARGINWIDTHN, m));
        return x + int(msg(editor, SCI_GETMARGINWIDTHN, margin)) / 2;
    };
    auto lineY = [editor](int line0) {
        const sptr_t pos = msg(editor, SCI_POSITIONFROMLINE, line0);
        return int(msg(editor, SCI_POINTYFROMPOSITION, 0, pos) + msg(editor, SCI_TEXTHEIGHT, line0) / 2);
    };
    QTest::mouseClick(editor->viewport(), Qt::LeftButton, Qt::NoModifier, QPoint(marginX(MARGIN_BOOKMARKS), lineY(0)));
    QTRY_VERIFY(editor->bookmarks().contains(1));
    QVERIFY(editor->isFoldableLine(1));
    QTest::mouseClick(editor->viewport(), Qt::LeftButton, Qt::NoModifier, QPoint(marginX(MARGIN_FOLD), lineY(1)));
    QTRY_VERIFY(editor->isFoldedLine(1));
    QVERIFY(!editor->isLineVisible(3));
    QCOMPARE(editor->toPlainText(), QStringLiteral("int main()\n{\n    return 0;\n}\n"));
}

// The flat tab look (owner's direction): a close cross only on the active and
// the hovered tab (a hidden one lets the click select the tab), a click on it
// closes that tab, and a long name is elided in the middle within 220 px.
void TestS4Views::tabCloseCrossOnActiveOrHoveredTab()
{
    regression::TempDir dir;
    const QString a = dir.filePath("a_rather_long_file_name_for_the_staging_environment.yaml");
    const QString b = dir.filePath("b.txt");
    QVERIFY(regression::writeBytes(a, "a\n"));
    QVERIFY(regression::writeBytes(b, "b\n"));
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *editorA = mw.openFile(a);
    Editor *editorB = mw.openFile(b);
    QVERIFY(editorA && editorB);
    QTabBar *bar = mw.tabWidget()->tabBar();
    const int indexA = mw.tabWidget()->indexOf(editorA);
    const int indexB = mw.tabWidget()->indexOf(editorB);
    QCOMPARE(bar->currentIndex(), indexB);
    QWidget *crossA = bar->tabButton(indexA, QTabBar::RightSide);
    QWidget *crossB = bar->tabButton(indexB, QTabBar::RightSide);
    QVERIFY(crossA && crossB);
    QVERIFY2(crossA->testAttribute(Qt::WA_TransparentForMouseEvents), "an inactive tab's cross takes clicks");
    QVERIFY(!crossB->testAttribute(Qt::WA_TransparentForMouseEvents));
    const QPointF over = bar->tabRect(indexA).center();
    QMouseEvent hover(QEvent::MouseMove, over, bar->mapToGlobal(over), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(bar, &hover);
    QVERIFY2(!crossA->testAttribute(Qt::WA_TransparentForMouseEvents), "hover did not reveal the cross");
    QCOMPARE(bar->elideMode(), Qt::ElideMiddle);
    QVERIFY(bar->tabRect(indexA).width() <= 220);

    const int before = mw.tabWidget()->count();
    QTest::mouseClick(crossB, Qt::LeftButton);
    QTRY_COMPARE(mw.tabWidget()->count(), before - 1);
    QCOMPARE(mw.tabWidget()->indexOf(editorA), indexA);
    QVERIFY(mw.currentEditor() != editorB);
}

PRIMEEDIT_REGRESSION_MAIN(TestS4Views)
