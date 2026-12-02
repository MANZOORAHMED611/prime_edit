// F3 regression tests, T3 the click rules (spec 2026-12-02-folder-pane.md
// §3.3): a single click opens a preview tab that the next click replaces in
// place; a double-click, Return, an edit, Save, File > Open or a double-click
// on the tab pins it. The suite's class is in test_f3_preview.h.
#include "test_f3_preview.h"

#include <QKeyEvent>

using namespace f3;

void TestF3Preview::cleanup()
{
    Document::setBufferFailureForTest(false);
    DocumentManager::instance().closeAllDocuments();
}

// Click A, then B: one preview tab, B, at A's index between two pinned tabs.
void TestF3Preview::clickThenClickReplacesAtTheSameIndex()
{
    regression::TempDir tmp;
    const QString x = tmp.filePath("x.txt"), y = tmp.filePath("y.txt");
    const QString a = tmp.filePath("tree/a.txt"), b = tmp.filePath("tree/b.txt");
    QVERIFY(makeFile(x) && makeFile(y) && makeFile(a) && makeFile(b));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.filePath("tree")));
    ModalGuard modals;
    QString error;
    QVERIFY(mw.openFileQuietly(x, &error));

    QVERIFY(clickRow(mw, a));
    QTRY_COMPARE(tabPaths(mw.tabWidget()), (QStringList{x, a}));
    QVERIFY(mw.openFileQuietly(y, &error));  // a pinned tab after the preview
    QCOMPARE(tabPaths(mw.tabWidget()), (QStringList{x, a, y}));
    QCOMPARE(previewIndexes(mw.tabWidget()), QList<int>{1});

    QVERIFY(clickRow(mw, b));
    QTRY_COMPARE(tabPaths(mw.tabWidget()), (QStringList{x, b, y}));
    QCOMPARE(previewIndexes(mw.tabWidget()), QList<int>{1});
    QVERIFY(barOf(mw.tabWidget())->isTabItalic(1));
    QVERIFY(!barOf(mw.tabWidget())->isTabItalic(0));
    QCOMPARE(mw.currentEditor(), editorFor(mw, b));
    QCOMPARE(modals.seen, QStringList());
}

// A double-click fires clicked first; the preview it opens is then pinned.
// The result is one pinned tab, and the editor has the focus.
void TestF3Preview::doubleClickPinsAndFocusesTheEditor()
{
    regression::TempDir tmp;
    const QString a = tmp.filePath("a.txt");
    QVERIFY(makeFile(a));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));

    QVERIFY(doubleClickRow(mw, a));
    QTRY_COMPARE(tabPaths(mw.tabWidget()), QStringList{a});
    QCOMPARE(previewIndexes(mw.tabWidget()), QList<int>());
    QTRY_COMPARE(QApplication::focusWidget(), static_cast<QWidget *>(editorFor(mw, a)));
}

void TestF3Preview::singleClickKeepsFocusInTheTree()
{
    regression::TempDir tmp;
    const QString a = tmp.filePath("a.txt");
    QVERIFY(makeFile(a));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));

    QVERIFY(clickRow(mw, a));
    QTRY_COMPARE(tabPaths(mw.tabWidget()), QStringList{a});
    QCOMPARE(previewIndexes(mw.tabWidget()), QList<int>{0});
    QTest::qWait(50);
    QCOMPARE(QApplication::focusWidget(), static_cast<QWidget *>(treeOf(mw)));
}

// Arrow keys move the selection and open nothing; Return on a file opens it
// pinned and moves the focus to the editor.
void TestF3Preview::arrowKeysOpenNothingAndReturnPins()
{
    regression::TempDir tmp;
    const QString a = tmp.filePath("a.txt"), b = tmp.filePath("b.txt");
    QVERIFY(makeFile(a) && makeFile(b));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    QVERIFY(clickRow(mw, a));
    QTRY_COMPARE(tabPaths(mw.tabWidget()), QStringList{a});

    QTreeView *tree = treeOf(mw);
    QTRY_COMPARE(modelOf(mw)->index(a).row(), 0);  // sorted: b is the row below a
    QTest::keyClick(tree, Qt::Key_Down);
    QTRY_COMPARE(tree->currentIndex(), modelOf(mw)->index(b));
    QTest::qWait(50);
    QCOMPARE(tabPaths(mw.tabWidget()), QStringList{a});

    QTest::keyClick(tree, Qt::Key_Return);
    QTRY_COMPARE(tabPaths(mw.tabWidget()), (QStringList{a, b}));
    QCOMPARE(previewIndexes(mw.tabWidget()), QList<int>{0});  // a is still the preview
    QTRY_COMPARE(QApplication::focusWidget(), static_cast<QWidget *>(editorFor(mw, b)));
}

// Step 1: a file already open is activated; its preview state is unchanged.
void TestF3Preview::clickingAnOpenFileActivatesIt()
{
    regression::TempDir tmp;
    const QString a = tmp.filePath("a.txt"), b = tmp.filePath("b.txt"), c = tmp.filePath("c.txt");
    QVERIFY(makeFile(a) && makeFile(b) && makeFile(c));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    QString error;
    QVERIFY(mw.openFileQuietly(a, &error));
    QVERIFY(clickRow(mw, b));
    QTRY_COMPARE(tabPaths(mw.tabWidget()), (QStringList{a, b}));
    QVERIFY(mw.openFileQuietly(c, &error));

    QVERIFY(clickRow(mw, a));
    QTRY_COMPARE(mw.currentEditor(), editorFor(mw, a));
    QCOMPARE(tabPaths(mw.tabWidget()), (QStringList{a, b, c}));
    QCOMPARE(previewIndexes(mw.tabWidget()), QList<int>{1});
    QVERIFY(clickRow(mw, b));
    QTRY_COMPARE(mw.currentEditor(), editorFor(mw, b));
    QCOMPARE(previewIndexes(mw.tabWidget()), QList<int>{1});
}

// Any other route to the same path goes through activateOpenEditor and pins.
void TestF3Preview::fileOpenOfThePreviewPathPins()
{
    regression::TempDir tmp;
    const QString a = tmp.filePath("a.txt");
    QVERIFY(makeFile(a));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    QVERIFY(clickRow(mw, a));
    QTRY_COMPARE(previewIndexes(mw.tabWidget()), QList<int>{0});

    QCOMPARE(mw.openFile(a), editorFor(mw, a));
    QCOMPARE(previewIndexes(mw.tabWidget()), QList<int>());
    QCOMPARE(tabPaths(mw.tabWidget()), QStringList{a});
}

// Save does not change `modified` on a clean document, so it pins explicitly.
void TestF3Preview::savePins()
{
    regression::TempDir tmp;
    const QString a = tmp.filePath("a.txt");
    QVERIFY(makeFile(a));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    QVERIFY(clickRow(mw, a));
    QTRY_COMPARE(previewIndexes(mw.tabWidget()), QList<int>{0});

    mw.saveFile();
    QCOMPARE(previewIndexes(mw.tabWidget()), QList<int>());
}

// C3: modifiedChanged(true) is the one edit hook, so a change that is not
// typing (an EOL conversion) pins too, before any draft can exist.
void TestF3Preview::eolConversionPins()
{
    regression::TempDir tmp;
    const QString a = tmp.filePath("a.txt");
    QVERIFY(makeFile(a, "one\ntwo\n"));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    QVERIFY(clickRow(mw, a));
    QTRY_COMPARE(previewIndexes(mw.tabWidget()), QList<int>{0});

    mw.convertToWindows();
    QVERIFY(editorFor(mw, a)->document()->isModified());
    QCOMPARE(previewIndexes(mw.tabWidget()), QList<int>());
}

// Typing pins; the next click then opens a second tab and closes nothing (C8).
void TestF3Preview::typingPinsAndTheNextClickOpensASecondTab()
{
    regression::TempDir tmp;
    const QString a = tmp.filePath("a.txt"), b = tmp.filePath("b.txt");
    QVERIFY(makeFile(a) && makeFile(b));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    ModalGuard modals;
    QVERIFY(clickRow(mw, a));
    QTRY_COMPARE(previewIndexes(mw.tabWidget()), QList<int>{0});

    Editor *editorA = editorFor(mw, a);
    editorA->setFocus();
    QTest::keyClicks(editorA, QStringLiteral("typed"));
    QVERIFY(editorA->document()->isModified());
    QCOMPARE(previewIndexes(mw.tabWidget()), QList<int>());

    QVERIFY(clickRow(mw, b));
    QTRY_COMPARE(tabPaths(mw.tabWidget()), (QStringList{a, b}));
    QCOMPARE(previewIndexes(mw.tabWidget()), QList<int>{1});
    QVERIFY(editorA->document()->isModified());
    QCOMPARE(modals.seen, QStringList());
}

// A double-click on the preview's own tab pins it.
void TestF3Preview::tabDoubleClickPins()
{
    regression::TempDir tmp;
    const QString a = tmp.filePath("a.txt");
    QVERIFY(makeFile(a));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    QVERIFY(clickRow(mw, a));
    QTRY_COMPARE(previewIndexes(mw.tabWidget()), QList<int>{0});

    TabBar *bar = barOf(mw.tabWidget());
    const QPoint at = bar->tabRect(0).center();
    QTest::mouseClick(bar, Qt::LeftButton, {}, at);
    QTest::mouseDClick(bar, Qt::LeftButton, {}, at);
    QTRY_COMPARE(previewIndexes(mw.tabWidget()), QList<int>());
    QCOMPARE(tabPaths(mw.tabWidget()), QStringList{a});  // no new tab either
}

PRIMEEDIT_REGRESSION_MAIN(TestF3Preview)
