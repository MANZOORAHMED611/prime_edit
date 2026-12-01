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
#include "support.h"

#include "core/document.h"
#include "core/texttransforms.h"
#include "editor_driver.h"
#include "ui/commandpalette.h"
#include "ui/editor.h"
#include "ui/mainwindow.h"
#include "ui/notificationbar.h"
#include "ui/searchdialog.h"
#include "ui/tabwidget.h"

#include <QAction>
#include <QClipboard>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMimeData>
#include <QSet>

namespace {

bool showActive(MainWindow &mw)
{
    mw.resize(1200, 800);
    mw.show();
    mw.activateWindow();
    return QTest::qWaitForWindowActive(&mw);
}

bool invoke(MainWindow &mw, const char *slot)
{
    return QMetaObject::invokeMethod(&mw, slot, Qt::DirectConnection);
}

QMenu *topMenu(MainWindow &mw, const QString &title)
{
    for (QAction *top : mw.menuBar()->actions()) {
        if (top->menu() && top->text().remove(QLatin1Char('&')) == title)
            return top->menu();
    }
    return nullptr;
}

QAction *menuItem(QMenu *menu, const QString &text)
{
    for (QAction *a : menu ? menu->actions() : QList<QAction *>()) {
        if (a->text().remove(QLatin1Char('&')) == text)
            return a;
    }
    return nullptr;
}

QAction *editMenuAction(MainWindow &mw, const QString &text)
{
    return menuItem(topMenu(mw, QStringLiteral("Edit")), text);
}

QString notificationText(MainWindow &mw)
{
    auto *bar = mw.findChild<NotificationBar *>();
    if (!bar || !bar->isVisible())
        return QString();
    QStringList parts;
    for (QLabel *label : bar->findChildren<QLabel *>())
        parts << label->text();
    return parts.join(QLatin1Char(' '));
}

void hideNotification(MainWindow &mw)
{
    if (auto *bar = mw.findChild<NotificationBar *>())
        bar->hide();
}

TabWidget *secondPane(MainWindow &mw)
{
    for (TabWidget *tw : mw.findChildren<TabWidget *>()) {
        if (tw != mw.tabWidget())
            return tw;
    }
    return nullptr;
}

Editor *openWith(MainWindow &mw, const regression::TempDir &dir, const QString &name,
                 const QByteArray &bytes)
{
    const QString path = dir.filePath(name);
    return regression::writeBytes(path, bytes) ? mw.openFile(path) : nullptr;
}

// A rectangle from (anchorLine, anchorCol) to (caretLine, caretCol), 0-based,
// on ASCII text, where bytes and UTF-16 positions agree.
void selectRectangle(Editor *e, int anchorLine, int anchorCol, int caretLine, int caretCol)
{
    e->send(SCI_SETRECTANGULARSELECTIONANCHOR, e->send(SCI_POSITIONFROMLINE, anchorLine) + anchorCol);
    e->send(SCI_SETRECTANGULARSELECTIONCARET, e->send(SCI_POSITIONFROMLINE, caretLine) + caretCol);
}

void setPlainClipboard(const QString &text)
{
    QApplication::clipboard()->setText(text);
}

// The paths a user pastes through.
enum class PastePath { CtrlV, EditMenu };

void pasteThrough(MainWindow &mw, Editor *e, PastePath path)
{
    if (path == PastePath::CtrlV)
        keyChord(e, Qt::Key_V, Qt::ControlModifier);
    else
        editMenuAction(mw, QStringLiteral("Paste"))->trigger();
}

} // namespace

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
    void removeEmptyLinesInSelectedLines();
    // Bug 3
    void readOnlyViewRefusesEveryTransformWithNotice();
    // Bug 4
    void columnPasteSingleLineFillsEveryRow_data();
    void columnPasteSingleLineFillsEveryRow();
    void columnPasteRectangularIsABlock_data();
    void columnPasteRectangularIsABlock();
    void columnPasteMultiLineGoesWholeIntoEveryRow_data();
    void columnPasteMultiLineGoesWholeIntoEveryRow();
    // Bug 5
    void windowMenuListsBothPanes();
    // Bug 6
    void movingOnlyPane1TabClosesEmptyView();
    void movingOnlyTabFromSingleViewKeepsOneView();
    // Bug 7
    void replaceAllInColumnSelectionStaysInside();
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

// With selected lines whose last one is empty, that line goes too.
void TestD1EditingUi::removeEmptyLinesInSelectedLines()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *e = openWith(mw, dir, QStringLiteral("sel.txt"), "x\n\ny\n");
    QVERIFY(e);
    selectRange(e, 0, 3);  // lines 1-2 ("x", ""), ending at column 0 of line 3
    QVERIFY(invoke(mw, "removeEmptyLines"));
    QCOMPARE(e->toPlainText(), QStringLiteral("x\ny\n"));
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
// pastes with SCI_PASTE and SC_MULTIPASTE_EACH: a single-line clipboard
// replaces the selection on every row.
void TestD1EditingUi::columnPasteSingleLineFillsEveryRow_data()
{
    QTest::addColumn<int>("path");
    QTest::newRow("Ctrl+V") << int(PastePath::CtrlV);
    QTest::newRow("Edit > Paste") << int(PastePath::EditMenu);
}

void TestD1EditingUi::columnPasteSingleLineFillsEveryRow()
{
    QFETCH(int, path);
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *e = openWith(mw, dir, QStringLiteral("col.txt"), "abc\ndef\nghi");
    QVERIFY(e);
    e->setFocus();
    selectRectangle(e, 0, 1, 2, 2);
    QVERIFY(e->isColumnSelectionActive());
    setPlainClipboard(QStringLiteral("X"));
    pasteThrough(mw, e, PastePath(path));
    QCOMPARE(e->toPlainText(), QStringLiteral("aXc\ndXf\ngXi"));
    undo(e);
    QCOMPARE(e->toPlainText(), QStringLiteral("abc\ndef\nghi"));
}

// A clipboard copied from a column selection pastes as a block at the
// rectangle's top-left corner, replacing the selection (Scintilla's
// rectangular paste, as in Notepad++).
void TestD1EditingUi::columnPasteRectangularIsABlock_data()
{
    columnPasteSingleLineFillsEveryRow_data();
}

void TestD1EditingUi::columnPasteRectangularIsABlock()
{
    QFETCH(int, path);
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *e = openWith(mw, dir, QStringLiteral("col.txt"), "abc\ndef\nghi");
    QVERIFY(e);
    e->setFocus();
    selectRectangle(e, 0, 0, 2, 1);  // a, d, g
    e->copy();
    QVERIFY(QApplication::clipboard()->mimeData()->hasFormat(QStringLiteral("text/x-rectangular-marker")));
    selectRectangle(e, 0, 1, 2, 2);  // b, e, h
    pasteThrough(mw, e, PastePath(path));
    QCOMPARE(e->toPlainText(), QStringLiteral("aac\nddf\nggi"));
}

// A multi-line clipboard that is not a rectangle goes whole into every row:
// Notepad++ pastes a column selection with SCI_PASTE (pasteToMultiSelection
// is for stream multi-selections only) and SC_MULTIPASTE_EACH.
void TestD1EditingUi::columnPasteMultiLineGoesWholeIntoEveryRow_data()
{
    columnPasteSingleLineFillsEveryRow_data();
}

void TestD1EditingUi::columnPasteMultiLineGoesWholeIntoEveryRow()
{
    QFETCH(int, path);
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *e = openWith(mw, dir, QStringLiteral("col.txt"), "abc\ndef\nghi");
    QVERIFY(e);
    e->setFocus();
    selectRectangle(e, 0, 1, 2, 2);  // b, e, h
    setPlainClipboard(QStringLiteral("1\n2"));
    pasteThrough(mw, e, PastePath(path));
    QCOMPARE(e->toPlainText(), QStringLiteral("a1\n2c\nd1\n2f\ng1\n2i"));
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
