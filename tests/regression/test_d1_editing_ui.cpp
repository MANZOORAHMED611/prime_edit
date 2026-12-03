// D1: editing and interface minors (QA on 1.1.1, Batch C reviews). Every
// MainWindow case drives a real window, offscreen.
// 1. Edit > EOL Conversion marked the file modified but left Undo disabled;
//    after typing, Undo removed the typing and kept the conversion. Notepad++
//    makes the conversion one undoable step.
// 2. Remove Empty Lines on "\n\n\n" gave "\n". Notepad++ removes the final
//    empty line too (Notepad_plus::removeEmptyLine): "" and "a\nb".
// 3. On a read-only view UPPERCASE and the other direct line commands did
//    nothing and said nothing; Reverse Line Order showed the notice.
// 4. (reproduced as Notepad++ behaviour, guard only) Ctrl+V and Edit > Paste
//    on a column selection: a rectangular clipboard is a block, any other
//    clipboard goes whole into every row, as Notepad++ does.
// 5. The Window menu listed pane 1's tabs only.
// 6. Moving pane 1's only tab to the other view left pane 1 empty.
// 7. Replace All "In selection" on a column selection replaced outside the
//    rectangle (it used the stream range from its start to its end).
// 8. (verify) The command palette holds raw QAction pointers; none may come
//    from a menu that is rebuilt.
#include "test_d1_editing_ui.h"

using namespace d1;

class TestD1EditingUi : public QObject
{
    Q_OBJECT

private slots:
    // Bug 1
    void eolConversionIsOneUndoStep();
    void eolConversionUndoKeepsTypingOrder();
    void eolConversionStillSavesAndDetectsMixed();
    // Bug 2
    void removeEmptyLinesMatchesNotepadPlusPlus_data();
    void removeEmptyLinesMatchesNotepadPlusPlus();
    void removeEmptyLinesInSelectedLines_data();
    void removeEmptyLinesInSelectedLines();
    // Bug 3
    void readOnlyViewRefusesEveryTransformWithNotice();
    // Bug 4
    void columnPasteMatchesNotepadPlusPlus_data();
    void columnPasteMatchesNotepadPlusPlus();
    // Bug 5
    void windowMenuListsBothPanes();
    // Bug 6
    void movingOnlyPane1TabClosesEmptyView();
    void movingOnlyTabFromSingleViewKeepsOneView();
    // Bug 7
    void replaceAllInColumnSelectionStaysInside();
    void replaceAllInTouchingSelectionsReplacesEdgeOnce();
    // Bug 8
    void commandPaletteHoldsNoRebuiltMenuAction();
};

// Bug 1: on a clean LF file, to CRLF is one step: Undo is enabled, reverts it
// and returns to clean; Redo reapplies it.
void TestD1EditingUi::eolConversionIsOneUndoStep()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *e = openWith(mw, dir, QStringLiteral("lf.txt"), "a\nb\n");
    QVERIFY(e);
    Document *doc = e->document();
    QVERIFY(!doc->isModified());

    QVERIFY(invoke(mw, "convertToWindows"));
    QCOMPARE(doc->lineEnding(), Document::Windows);
    QVERIFY(doc->isModified());
    QVERIFY(e->canUndo());
    QVERIFY(editMenuAction(mw, QStringLiteral("Undo"))->isEnabled());

    editMenuAction(mw, QStringLiteral("Undo"))->trigger();
    QCOMPARE(doc->lineEnding(), Document::Unix);
    QVERIFY(!doc->isModified());
    QCOMPARE(e->toPlainText(), QStringLiteral("a\nb\n"));
    QVERIFY(e->canRedo());
    QVERIFY(editMenuAction(mw, QStringLiteral("Redo"))->isEnabled());

    editMenuAction(mw, QStringLiteral("Redo"))->trigger();
    QCOMPARE(doc->lineEnding(), Document::Windows);
    QVERIFY(doc->isModified());
}

// Typing, then converting: the first Undo reverts the conversion and keeps
// the typing; the second removes the typing.
void TestD1EditingUi::eolConversionUndoKeepsTypingOrder()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *e = openWith(mw, dir, QStringLiteral("lf.txt"), "a\n");
    QVERIFY(e);
    moveTo(e, 0);
    typeText(e, QStringLiteral("x"));
    QVERIFY(invoke(mw, "convertToMac"));
    QCOMPARE(e->document()->lineEnding(), Document::ClassicMac);

    undo(e);
    QCOMPARE(e->document()->lineEnding(), Document::Unix);
    QCOMPARE(e->toPlainText(), QStringLiteral("xa\n"));
    undo(e);
    QCOMPARE(e->toPlainText(), QStringLiteral("a\n"));
    QCOMPARE(e->document()->lineEnding(), Document::Unix);
    QVERIFY(!e->document()->isModified());
}

// The save path still writes the document's ending, and a file loaded with
// mixed endings still reports it, through a conversion and its Undo.
void TestD1EditingUi::eolConversionStillSavesAndDetectsMixed()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *e = openWith(mw, dir, QStringLiteral("mixed.txt"), "a\r\nb\nc\r\n");
    QVERIFY(e);
    Document *doc = e->document();
    QCOMPARE(doc->lineEnding(), Document::Windows);
    QVERIFY(doc->hadMixedLineEndings());

    QVERIFY(invoke(mw, "convertToUnix"));
    undo(e);
    QCOMPARE(doc->lineEnding(), Document::Windows);
    QVERIFY(doc->hadMixedLineEndings());
    redo(e);
    QVERIFY(invoke(mw, "saveFile"));
    QCOMPARE(regression::readBytes(dir.filePath("mixed.txt")), QByteArray("a\nb\nc\n"));
    QVERIFY(!doc->isModified());

    // Undo past the save point: the ending reverts and the file is modified.
    undo(e);
    QCOMPARE(doc->lineEnding(), Document::Windows);
    QVERIFY(doc->isModified());
    QVERIFY(invoke(mw, "saveFile"));
    QCOMPARE(regression::readBytes(dir.filePath("mixed.txt")), QByteArray("a\r\nb\r\nc\r\n"));
}

// Bug 2: Notepad++ (Notepad_plus::removeEmptyLine) deletes every empty line,
// the one after a final EOL included, so the result never ends in an empty line.
void TestD1EditingUi::removeEmptyLinesMatchesNotepadPlusPlus_data()
{
    QTest::addColumn<bool>("blanks");
    QTest::addColumn<QString>("in");
    QTest::addColumn<QString>("out");
    QTest::newRow("all empty") << false << "\n\n\n" << "";
    QTest::newRow("trailing empty line") << false << "a\n\nb\n" << "a\nb";
    QTest::newRow("crlf trailing") << false << "a\r\n\r\nb\r\n" << "a\r\nb";
    QTest::newRow("no trailing eol") << false << "a\n\nb" << "a\nb";
    QTest::newRow("blank keeps blanks") << false << "a\n \n" << "a\n ";
    QTest::newRow("blanks: all blank") << true << " \n\t\n" << "";
    QTest::newRow("blanks: trailing eol") << true << "a\n \nb\n" << "a\nb";
}

void TestD1EditingUi::removeEmptyLinesMatchesNotepadPlusPlus()
{
    QFETCH(bool, blanks);
    QFETCH(QString, in);
    QFETCH(QString, out);
    const QString got = blanks ? TextTransforms::removeBlankLines(in) : TextTransforms::removeEmptyLines(in);
    QCOMPARE(got, out);
}

// Selected lines, as Notepad++: each empty (or blank) selected line goes with
// its own EOL; a selection reaching the end also loses the final empty line.
// end < 0: no selection.
void TestD1EditingUi::removeEmptyLinesInSelectedLines_data()
{
    QTest::addColumn<QString>("slot");
    QTest::addColumn<QString>("in");
    QTest::addColumn<int>("start");
    QTest::addColumn<int>("end");
    QTest::addColumn<QString>("out");
    const QString empty = QStringLiteral("removeEmptyLines");
    QTest::newRow("last selected empty") << empty << "x\n\ny\n" << 0 << 3 << "x\ny\n";
    QTest::newRow("only empty lines") << empty << "a\n\n\nb\n" << 2 << 4 << "a\nb\n";
    QTest::newRow("one empty line") << empty << "a\n\n\nb\n" << 2 << 3 << "a\n\nb\n";
    QTest::newRow("all selected") << empty << "a\n\nb\n\n" << 0 << 6 << "a\nb";
    QTest::newRow("no selection") << empty << "a\n\nb\n\n" << 0 << -1 << "a\nb";
    QTest::newRow("blank kept") << empty << "a\n \n\nb\n" << 2 << 5 << "a\n \nb\n";
    QTest::newRow("blanks") << QStringLiteral("removeEmptyLinesWithBlanks") << "a\n \n\nb\n" << 2 << 5
                            << "a\nb\n";
}

void TestD1EditingUi::removeEmptyLinesInSelectedLines()
{
    QFETCH(QString, slot);
    QFETCH(QString, in);
    QFETCH(int, start);
    QFETCH(int, end);
    QFETCH(QString, out);
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *e = openWith(mw, dir, QStringLiteral("sel.txt"), in.toUtf8());
    QVERIFY(e);
    if (end >= 0)
        selectRange(e, start, end);
    QVERIFY(invoke(mw, slot.toLatin1().constData()));
    QCOMPARE(e->toPlainText(), out);
}

// Review note: two stream selections that touch both see a zero-length match
// at their shared edge; it is replaced once.
void TestD1EditingUi::replaceAllInTouchingSelectionsReplacesEdgeOnce()
{
    Document doc;
    Editor editor(&doc);
    setEditorText(&editor, QStringLiteral("abcd\n"));
    editor.send(SCI_SETSELECTION, 1, 0);
    editor.send(SCI_ADDSELECTION, 2, 1);
    QCOMPARE(int(editor.send(SCI_GETSELECTIONS)), 2);
    SearchEngine::Options options;
    options.mode = SearchEngine::Regex;
    const int count = editor.replaceMatches(TransformScope::Selection, [&](const QString &t, int from, int to) {
        return SearchEngine().replacements(t, from, to, {QStringLiteral("(?=b)|(?<=a)"), QStringLiteral("X"),
                                                         options});
    });
    QCOMPARE(editor.toPlainText(), QStringLiteral("aXbcd\n"));
    QCOMPARE(count, 1);
}

// Bug 3: every Edit command that would change the text of a read-only view
// (here a LongLineView) shows the same notice as Reverse Line Order.
void TestD1EditingUi::readOnlyViewRefusesEveryTransformWithNotice()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Document::setLongLineThresholdForTest(1024);
    Editor *e = openWith(mw, dir, QStringLiteral("long.json"), QByteArray(5000, 'a') + "\nshort\nshort\n");
    Document::setLongLineThresholdForTest(-1);
    QVERIFY(e);
    QCOMPARE(e->document()->viewKind(), ViewKind::LongLineView);
    QVERIFY(e->isReadOnly());
    const QString before = e->rawText();
    const char *commands[] = {"toUpperCase", "toLowerCase", "duplicateLine", "deleteLine", "moveLineUp",
                           "moveLineDown", "toggleComment", "removeDuplicateLines", "joinLines"};
    for (const char *slot : commands) {
        hideNotification(mw);
        selectRange(e, 5001, 5006);  // "short" on line 2
        QVERIFY2(invoke(mw, slot), slot);
        QVERIFY2(notificationText(mw).contains(QStringLiteral("read-only, so it was not changed")),
                 qPrintable(QString::fromLatin1(slot) + ": '" + notificationText(mw) + "'"));
        QCOMPARE(e->rawText(), before);
    }
    hideNotification(mw);
    menuItem(editMenuAction(mw, QStringLiteral("Line Operations"))->menu(),
             QStringLiteral("Insert Blank Line Above Current"))->trigger();
    QVERIFY2(notificationText(mw).contains(QStringLiteral("read-only")), "Insert Blank Line Above");
    QCOMPARE(e->rawText(), before);
}

// Bug 4. "abc\ndef\nghi" with b, e, h selected as a rectangle. Notepad++
// pastes a column selection with SCI_PASTE (its pasteToMultiSelection is for
// stream multi-selections only) and SC_MULTIPASTE_EACH: a clipboard copied
// from a column selection is a block at the rectangle's top-left corner,
// any other clipboard replaces the selection on every row, whole.
void TestD1EditingUi::columnPasteMatchesNotepadPlusPlus_data()
{
    QTest::addColumn<int>("path");
    QTest::addColumn<QString>("clip");  // empty: copy a, d, g as a rectangle
    QTest::addColumn<QString>("out");
    for (const auto &[path, name] : {std::pair{PastePath::CtrlV, "Ctrl+V"}, {PastePath::EditMenu, "Edit > Paste"}}) {
        QTest::addRow("%s, one line", name) << int(path) << "X" << "aXc\ndXf\ngXi";
        QTest::addRow("%s, rectangle", name) << int(path) << "" << "aac\nddf\nggi";
        QTest::addRow("%s, two lines", name) << int(path) << "1\n2" << "a1\n2c\nd1\n2f\ng1\n2i";
    }
}

void TestD1EditingUi::columnPasteMatchesNotepadPlusPlus()
{
    QFETCH(int, path);
    QFETCH(QString, clip);
    QFETCH(QString, out);
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *e = openWith(mw, dir, QStringLiteral("col.txt"), "abc\ndef\nghi");
    QVERIFY(e);
    e->setFocus();
    if (clip.isEmpty()) {
        selectRectangle(e, 0, 0, 2, 1);
        e->copy();
        QVERIFY(QApplication::clipboard()->mimeData()->hasFormat(QStringLiteral("text/x-rectangular-marker")));
    } else {
        QApplication::clipboard()->setText(clip);
    }
    selectRectangle(e, 0, 1, 2, 2);
    QVERIFY(e->isColumnSelectionActive());
    pasteThrough(mw, e, PastePath(path));
    QCOMPARE(e->toPlainText(), out);
    undo(e);
    QCOMPARE(e->toPlainText(), QStringLiteral("abc\ndef\nghi"));
}

// Bug 5: the Window menu lists pane 2's documents too, and choosing one
// activates it in its own pane.
void TestD1EditingUi::windowMenuListsBothPanes()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *one = openWith(mw, dir, QStringLiteral("one.txt"), "1\n");
    Editor *two = openWith(mw, dir, QStringLiteral("two.txt"), "2\n");
    QVERIFY(one && two);
    QVERIFY(invoke(mw, "moveToOtherView"));  // two.txt to pane 2
    TabWidget *pane2 = secondPane(mw);
    QVERIFY(pane2 && pane2->indexOf(two) >= 0);
    mw.tabWidget()->currentWidget()->setFocus();
    QCOMPARE(mw.currentEditor(), one);

    QMenu *window = topMenu(mw, QStringLiteral("Window"));
    QVERIFY(window);
    emit window->aboutToShow();
    QAction *twoItem = menuItem(window, QStringLiteral("two.txt"));
    QVERIFY2(menuItem(window, QStringLiteral("one.txt")), "pane 1 document missing");
    QVERIFY2(twoItem, "pane 2 document missing from the Window menu");
    twoItem->trigger();
    QCOMPARE(mw.currentEditor(), two);
    QCOMPARE(pane2->currentWidget(), two);
}

// Bug 6: pane 1's only tab moved to pane 2 leaves one view showing every
// document, the moved one current (Notepad++ closes the emptied view).
void TestD1EditingUi::movingOnlyPane1TabClosesEmptyView()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *one = openWith(mw, dir, QStringLiteral("one.txt"), "1\n");
    Editor *two = openWith(mw, dir, QStringLiteral("two.txt"), "2\n");
    QVERIFY(one && two);
    QVERIFY(invoke(mw, "moveToOtherView"));  // two.txt to pane 2
    QVERIFY(mw.isSplit());
    mw.tabWidget()->setCurrentWidget(one);
    one->setFocus();
    QCOMPARE(mw.tabWidget()->count(), 1);

    QVERIFY(invoke(mw, "moveToOtherView"));  // pane 1's only tab
    QVERIFY2(!mw.isSplit(), "an empty pane 1 was left on screen");
    QCOMPARE(mw.tabWidget()->count(), 2);
    QVERIFY(mw.tabWidget()->indexOf(one) >= 0 && mw.tabWidget()->indexOf(two) >= 0);
    QCOMPARE(mw.currentEditor(), one);
}

void TestD1EditingUi::movingOnlyTabFromSingleViewKeepsOneView()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *one = openWith(mw, dir, QStringLiteral("one.txt"), "1\n");
    QVERIFY(one);
    QCOMPARE(mw.tabWidget()->count(), 1);
    QVERIFY(invoke(mw, "moveToOtherView"));
    QVERIFY2(!mw.isSplit() || mw.tabWidget()->count() > 0, "an empty pane 1 was left on screen");
    QCOMPARE(mw.currentEditor(), one);
}

// Bug 7: "xx" on three lines, the second column selected as a rectangle;
// Replace All x -> y In selection changes only that column.
void TestD1EditingUi::replaceAllInColumnSelectionStaysInside()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *e = openWith(mw, dir, QStringLiteral("rect.txt"), "xx\nxx\nxx\n");
    QVERIFY(e);
    QVERIFY(invoke(mw, "find"));
    auto *dialog = mw.findChild<SearchDialog *>();
    QVERIFY(dialog);
    selectRectangle(e, 0, 1, 2, 2);
    QVERIFY(e->isColumnSelectionActive());
    dialog->setSearchText(QStringLiteral("x"));
    dialog->setReplaceText(QStringLiteral("y"));
    dialog->setInSelection(true);
    emit dialog->replaceAll();
    QCOMPARE(e->toPlainText(), QStringLiteral("xy\nxy\nxy\n"));
    undo(e);
    QCOMPARE(e->toPlainText(), QStringLiteral("xx\nxx\nxx\n"));
}

// Bug 8 (verify): every action the palette offers is still alive after the
// Window and recent-files menus are rebuilt, and triggering one is safe
// (run under ASan). The palette is filled once, from menus that are not
// rebuilt; a rebuilt submenu's items must never be among them.
void TestD1EditingUi::commandPaletteHoldsNoRebuiltMenuAction()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    QVERIFY(openWith(mw, dir, QStringLiteral("one.txt"), "1\n"));
    QVERIFY(invoke(mw, "showCommandPalette"));
    auto *palette = mw.findChild<CommandPalette *>();
    QVERIFY(palette);
    palette->hide();
    auto *list = palette->findChild<QListWidget *>();
    QVERIFY(list && list->count() > 0);
    QSet<QAction *> offered;
    for (int i = 0; i < list->count(); ++i)
        offered.insert(list->item(i)->data(Qt::UserRole).value<QAction *>());

    QVERIFY(openWith(mw, dir, QStringLiteral("two.txt"), "2\n"));  // Window menu and recent files rebuilt
    emit topMenu(mw, QStringLiteral("Window"))->aboutToShow();
    QVERIFY(invoke(mw, "updateRecentFilesMenu"));
    const QList<QAction *> live = mw.findChildren<QAction *>();
    const QSet<QAction *> alive(live.begin(), live.end());
    for (QAction *a : offered)
        QVERIFY2(alive.contains(a), "the palette holds an action that was deleted");

    QVERIFY(invoke(mw, "showCommandPalette"));
    palette->findChild<QLineEdit *>()->setText(QStringLiteral("Select All"));
    QVERIFY(list->count() > 0);
    QTest::keyClick(palette, Qt::Key_Return);
    QVERIFY(!palette->isVisible());
}

PRIMEEDIT_REGRESSION_MAIN(TestD1EditingUi)

#include "test_d1_editing_ui.moc"
