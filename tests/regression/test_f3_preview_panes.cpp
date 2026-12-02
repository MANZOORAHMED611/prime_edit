// F3 regression tests, T3 across panes (spec 2026-12-02-folder-pane.md §3.3):
// the replacement order never empties a pane (cases a and b), a failed open
// leaves the old preview where it was (c, C8), unsplit and Move to Other View
// keep one preview per pane (C2), Open Recent, and rapid clicks.
#include "test_f3_preview.h"

using namespace f3;

namespace {

// The split slots are private: invoked as the menu actions invoke them.
bool invokeSlot(MainWindow &mw, const char *slot)
{
    return QMetaObject::invokeMethod(&mw, slot, Qt::DirectConnection);
}

} // namespace

// (a) Pane 2 holds only a preview tab; a click opens the new file first, so
// closing the old preview never empties pane 2 and never unsplits.
void TestF3Preview::splitPaneTwoWithOnlyAPreviewKeepsThePane()
{
    regression::TempDir tmp;
    const QString x = tmp.filePath("x.txt"), y = tmp.filePath("y.txt");
    const QString a = tmp.filePath("tree/a.txt"), b = tmp.filePath("tree/b.txt");
    QVERIFY(makeFile(x) && makeFile(y) && makeFile(a) && makeFile(b));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.filePath("tree")));
    ModalGuard modals;
    QString error;
    QVERIFY(mw.openFileQuietly(x, &error) && mw.openFileQuietly(y, &error));
    QVERIFY(invokeSlot(mw, "moveToOtherView"));  // y into pane 2, which becomes the active pane
    TabWidget *pane2 = secondPane(mw);
    QVERIFY(pane2);
    QVERIFY(clickRow(mw, a));
    QTRY_COMPARE(tabPaths(pane2), (QStringList{y, a}));
    emit pane2->tabCloseRequested(0);  // pane 2 now holds only the preview
    QTRY_COMPARE(tabPaths(pane2), QStringList{a});
    QCOMPARE(previewIndexes(pane2), QList<int>{0});

    QVERIFY(clickRow(mw, b));
    QTRY_COMPARE(tabPaths(pane2), QStringList{b});
    QVERIFY(mw.isSplit());
    QCOMPARE(secondPane(mw), pane2);
    QCOMPARE(previewIndexes(pane2), QList<int>{0});
    QCOMPARE(tabPaths(mw.tabWidget()), QStringList{x});
    QCOMPARE(modals.seen, QStringList());
}

// (b) Pane 1 holds only a preview tab: the click leaves no Untitled tab.
void TestF3Preview::paneOneWithOnlyAPreviewGetsNoUntitled()
{
    regression::TempDir tmp;
    const QString a = tmp.filePath("a.txt"), b = tmp.filePath("b.txt");
    QVERIFY(makeFile(a) && makeFile(b));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    QVERIFY(clickRow(mw, a));
    QTRY_COMPARE(tabPaths(mw.tabWidget()), QStringList{a});  // the pristine Untitled went

    QSignalSpy created(&DocumentManager::instance(), &DocumentManager::documentCreated);
    QVERIFY(clickRow(mw, b));
    QTRY_COMPARE(tabPaths(mw.tabWidget()), QStringList{b});
    QTest::qWait(50);
    QCOMPARE(tabPaths(mw.tabWidget()), QStringList{b});
    QCOMPARE(created.count(), 0);  // no Untitled document came and went
    QCOMPARE(previewIndexes(mw.tabWidget()), QList<int>{0});
}

// (c) C8: the new file fails to open. The old preview tab stays at the same
// index, unchanged, and the notification bar shows the error; no dialog.
void TestF3Preview::failedOpenLeavesThePreviewAndNotifies()
{
    regression::TempDir tmp;
    const QString x = tmp.filePath("x.txt");
    const QString a = tmp.filePath("tree/a.txt"), b = tmp.filePath("tree/b.txt");
    QVERIFY(makeFile(x) && makeFile(a) && makeFile(b));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.filePath("tree")));
    ModalGuard modals;
    QString error;
    QVERIFY(clickRow(mw, a));
    QTRY_COMPARE(tabPaths(mw.tabWidget()), QStringList{a});
    QVERIFY(mw.openFileQuietly(x, &error));
    QCOMPARE(tabPaths(mw.tabWidget()), (QStringList{a, x}));
    Editor *previewA = editorFor(mw, a);

    Document::setBufferFailureForTest(true);
    QVERIFY(clickRow(mw, b));
    QTRY_VERIFY(notificationText(mw).contains(QStringLiteral("b.txt")));
    Document::setBufferFailureForTest(false);
    QCOMPARE(tabPaths(mw.tabWidget()), (QStringList{a, x}));
    QCOMPARE(editorFor(mw, a), previewA);
    QCOMPARE(previewIndexes(mw.tabWidget()), QList<int>{0});
    QCOMPARE(modals.seen, QStringList());
}

// C2: unsplit pins every editor it moves, so pane 1 keeps one preview.
void TestF3Preview::unsplitLeavesAtMostOnePreview()
{
    regression::TempDir tmp;
    const QString x = tmp.filePath("x.txt"), y = tmp.filePath("y.txt");
    const QString a = tmp.filePath("tree/a.txt"), b = tmp.filePath("tree/b.txt");
    QVERIFY(makeFile(x) && makeFile(y) && makeFile(a) && makeFile(b));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.filePath("tree")));
    QString error;
    QVERIFY(mw.openFileQuietly(x, &error) && mw.openFileQuietly(y, &error));
    QVERIFY(invokeSlot(mw, "moveToOtherView"));  // y to pane 2, now active
    TabWidget *pane2 = secondPane(mw);
    QVERIFY(clickRow(mw, a));  // a preview in pane 2
    QTRY_COMPARE(tabPaths(pane2), (QStringList{y, a}));
    QVERIFY(invokeSlot(mw, "focusOtherSplit"));  // pane 1 active
    QTRY_VERIFY(mw.tabWidget()->isAncestorOf(QApplication::focusWidget()));
    QVERIFY(clickRow(mw, b));  // a preview in pane 1
    QTRY_COMPARE(tabPaths(mw.tabWidget()), (QStringList{x, b}));
    QCOMPARE(previewIndexes(pane2), QList<int>{1});
    QCOMPARE(previewIndexes(mw.tabWidget()), QList<int>{1});

    QVERIFY(invokeSlot(mw, "closeSplit"));
    QVERIFY(!mw.isSplit());
    QCOMPARE(previewIndexes(mw.tabWidget()).size(), 1);
    QVERIFY(!editorFor(mw, a)->isPreviewTab());
}

void TestF3Preview::moveToOtherViewPins()
{
    regression::TempDir tmp;
    const QString x = tmp.filePath("x.txt"), a = tmp.filePath("tree/a.txt");
    QVERIFY(makeFile(x) && makeFile(a));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.filePath("tree")));
    QString error;
    QVERIFY(mw.openFileQuietly(x, &error));
    QVERIFY(clickRow(mw, a));
    QTRY_COMPARE(tabPaths(mw.tabWidget()), (QStringList{x, a}));
    editorFor(mw, a)->setFocus();  // the preview is the active pane's current tab

    QVERIFY(invokeSlot(mw, "moveToOtherView"));
    TabWidget *pane2 = secondPane(mw);
    QVERIFY(pane2);
    QCOMPARE(tabPaths(pane2), QStringList{a});
    QCOMPARE(previewIndexes(pane2), QList<int>());
}

// A preview open leaves Open Recent alone; pinning records the file.
void TestF3Preview::previewSkipsOpenRecentAndPinningRecords()
{
    regression::TempDir tmp;
    const QString a = tmp.filePath("a.txt"), b = tmp.filePath("b.txt");
    QVERIFY(makeFile(a) && makeFile(b));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    DocumentManager &manager = DocumentManager::instance();
    const QStringList before = manager.recentFiles();

    QVERIFY(clickRow(mw, a));
    QTRY_COMPARE(tabPaths(mw.tabWidget()), QStringList{a});
    QVERIFY(clickRow(mw, b));
    QTRY_COMPARE(tabPaths(mw.tabWidget()), QStringList{b});
    QCOMPARE(manager.recentFiles(), before);

    QVERIFY(doubleClickRow(mw, b));
    QTRY_COMPARE(previewIndexes(mw.tabWidget()), QList<int>());
    QCOMPARE(manager.recentFiles().value(0), b);
    QVERIFY(!manager.recentFiles().contains(a));
}

// Five clicks in a row leave one preview tab, showing the last file.
void TestF3Preview::fiveRapidClicksLeaveOnePreview()
{
    regression::TempDir tmp;
    QStringList files;
    for (int i = 0; i < 5; ++i) {
        files << tmp.filePath(QStringLiteral("f%1.txt").arg(i));
        QVERIFY(makeFile(files.last()));
    }
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    for (const QString &file : files) QTRY_VERIFY(rowRect(mw, file).isValid());

    for (const QString &file : files) {  // no wait between the clicks
        const QRect rect = rowRect(mw, file);
        QTest::mouseClick(treeOf(mw)->viewport(), Qt::LeftButton, {}, rect.center(), 1);
    }
    QTRY_COMPARE(tabPaths(mw.tabWidget()), QStringList{files.last()});
    QCOMPARE(previewIndexes(mw.tabWidget()), QList<int>{0});
}

// A click that arrives while an open is running is coalesced: only the most
// recent pending click runs when the open returns.
void TestF3Preview::clicksDuringAnOpenAreCoalesced()
{
    regression::TempDir tmp;
    QStringList files;
    for (int i = 0; i < 5; ++i) {
        files << tmp.filePath(QStringLiteral("f%1.txt").arg(i));
        QVERIFY(makeFile(files.last()));
    }
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    FileExplorer *explorer = explorerOf(mw);
    QStringList opened;
    connect(&DocumentManager::instance(), &DocumentManager::documentOpened, &mw, [&](Document *doc) {
        opened << doc->filePath();
        if (opened.size() == 1) {  // clicks 2 to 5 arrive while the first open runs
            for (int i = 1; i < 5; ++i) emit explorer->fileActivated(files[i], FileExplorer::Mode::Preview);
        }
    });

    emit explorer->fileActivated(files[0], FileExplorer::Mode::Preview);
    QTRY_COMPARE(tabPaths(mw.tabWidget()), QStringList{files.last()});
    QCOMPARE(opened, (QStringList{files[0], files[4]}));
    QCOMPARE(previewIndexes(mw.tabWidget()), QList<int>{0});
}

// Umar m1 (PR #65): the old preview is pinned while the new file's open is
// running (here by a double-click on its tab). It is no longer a preview, so
// the new file must not take its place: both tabs stay, the new one last.
void TestF3Preview::previewPinnedDuringTheOpenIsKept()
{
    regression::TempDir tmp;
    const QString a = tmp.filePath("a.txt"), b = tmp.filePath("b.txt");
    QVERIFY(makeFile(a) && makeFile(b));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    QVERIFY(clickRow(mw, a));
    QTRY_COMPARE(previewIndexes(mw.tabWidget()), QList<int>{0});
    TabWidget *pane = mw.tabWidget();
    connect(&DocumentManager::instance(), &DocumentManager::documentOpened, &mw, [pane](Document *doc) {
        if (doc->filePath().endsWith(QStringLiteral("b.txt"))) emit pane->tabBarDoubleClicked(0);
    });

    emit explorerOf(mw)->fileActivated(b, FileExplorer::Mode::Preview);
    QTRY_COMPARE(tabPaths(pane), (QStringList{a, b}));
    QCOMPARE(previewIndexes(pane), QList<int>{1});
}
