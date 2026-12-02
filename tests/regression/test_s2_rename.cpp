// T3 (test_s2_rename.h): Rename through the folder pane keeps every open
// document under the item open, whatever spelling it was opened with, and
// moves its path-keyed state (C4); a refused rename changes nothing (C2).
#include "test_s2_rename.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

using namespace s2ui;
using s2rename::renameVia;

namespace {

bool invokeSlot(MainWindow &mw, const char *slot)
{
    return QMetaObject::invokeMethod(&mw, slot, Qt::DirectConnection);
}

QString sessionFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/session.json");
}

} // namespace

void TestS2Rename::initTestCase()
{
    prepareScratchData();
}

void TestS2Rename::cleanup()
{
    DocumentManager::instance().clearRecentFiles();
}

void TestS2Rename::closedFile()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("old.txt"), "data\n"));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    UiScript script;
    QVERIFY(renameVia(mw, script, tmp.filePath("old.txt"), QStringLiteral("new.txt")));
    QTRY_VERIFY_WITH_TIMEOUT(exists(tmp.filePath("new.txt")), 5000);
    QVERIFY(!exists(tmp.filePath("old.txt")));
    QCOMPARE(regression::readBytes(tmp.filePath("new.txt")), QByteArray("data\n"));
    QTRY_COMPARE(modelOf(mw)->filePath(treeOf(mw)->currentIndex()), tmp.filePath("new.txt"));
    QVERIFY2(script.unexpected.isEmpty(), qPrintable(script.unexpected.join('\n')));
}

void TestS2Rename::openCleanFileKeepsItsTab()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("a.txt")));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    Editor *editor = mw.openFile(tmp.filePath("a.txt"));
    QVERIFY(editor);
    UiScript script;
    QVERIFY(renameVia(mw, script, tmp.filePath("a.txt"), QStringLiteral("b.txt")));
    QTRY_COMPARE_WITH_TIMEOUT(editor->document()->filePath(), tmp.filePath("b.txt"), 5000);
    QCOMPARE(editorFor(mw, tmp.filePath("b.txt")), editor);  // the same tab
    QCOMPARE(tabTextOf(editor), QStringLiteral("b.txt"));
    QVERIFY(!editor->document()->isModified());
    QVERIFY(mw.windowTitle().contains(tmp.filePath("b.txt")));
    QVERIFY(DocumentManager::instance().watchedFiles().contains(tmp.filePath("b.txt")));
}

void TestS2Rename::openModifiedFileKeepsTextUndoAndCursor()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("m.txt"), "base\n"));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    Editor *editor = mw.openFile(tmp.filePath("m.txt"));
    QVERIFY(editor);
    editor->setFocus();
    QTest::keyClicks(editor, QStringLiteral("typed"));
    const QString text = editor->toPlainText();
    const int cursor = editor->cursorPosition();
    QVERIFY(editor->document()->isModified());
    UiScript script;
    QVERIFY(renameVia(mw, script, tmp.filePath("m.txt"), QStringLiteral("n.txt")));
    QTRY_COMPARE_WITH_TIMEOUT(editor->document()->filePath(), tmp.filePath("n.txt"), 5000);
    QCOMPARE(editor->toPlainText(), text);
    QCOMPARE(editor->cursorPosition(), cursor);
    QVERIFY(editor->document()->isModified());
    QCOMPARE(tabTextOf(editor), QStringLiteral("n.txt *"));
    for (int i = 0; i < 5; ++i) editor->undo();
    QCOMPARE(editor->toPlainText(), QStringLiteral("base\n"));
}

void TestS2Rename::folderWithTwoOpenFiles()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("dir/one.txt")));
    QVERIFY(makeFile(tmp.filePath("dir/deep/two.txt")));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    Editor *one = mw.openFile(tmp.filePath("dir/one.txt"));
    Editor *two = mw.openFile(tmp.filePath("dir/deep/two.txt"));
    QVERIFY(one && two);
    UiScript script;
    QVERIFY(renameVia(mw, script, tmp.filePath("dir"), QStringLiteral("moved")));
    QTRY_COMPARE_WITH_TIMEOUT(one->document()->filePath(), tmp.filePath("moved/one.txt"), 5000);
    QCOMPARE(two->document()->filePath(), tmp.filePath("moved/deep/two.txt"));
    QVERIFY(mw.windowTitle().contains(tmp.filePath("moved/deep/two.txt")));
}

// R1-2: opened as root/link/x.txt, renamed through the pane's real path.
void TestS2Rename::fileOpenedThroughASymlinkedFolder()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("real/x.txt")));
    QVERIFY(QFile::link(tmp.filePath("real"), tmp.filePath("link")));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    Editor *editor = mw.openFile(tmp.filePath("link/x.txt"));
    QVERIFY(editor);
    UiScript script;
    QVERIFY(renameVia(mw, script, tmp.filePath("real"), QStringLiteral("real2")));
    QTRY_COMPARE_WITH_TIMEOUT(editor->document()->filePath(), tmp.filePath("real2/x.txt"), 5000);
    QVERIFY(exists(tmp.filePath("real2/x.txt")));
}

// A background tab's owed reload bar is keyed by path; it follows the rename.
void TestS2Rename::pendingReloadMovesToTheNewPath()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("bg.txt"), "v1\n"));
    QVERIFY(makeFile(tmp.filePath("fg.txt")));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    Editor *bg = mw.openFile(tmp.filePath("bg.txt"));
    Editor *fg = mw.openFile(tmp.filePath("fg.txt"));
    QVERIFY(bg && fg);
    QTest::qWait(1100);  // a new mtime second
    QVERIFY(regression::writeBytes(tmp.filePath("bg.txt"), "v2\n"));
    QTest::qWait(800);  // the change is owed to the background tab
    QVERIFY(barText(mw).isEmpty());
    UiScript script;
    QVERIFY(renameVia(mw, script, tmp.filePath("bg.txt"), QStringLiteral("bg2.txt")));
    QTRY_COMPARE_WITH_TIMEOUT(bg->document()->filePath(), tmp.filePath("bg2.txt"), 5000);
    mw.tabWidget()->setCurrentWidget(bg);
    QTRY_VERIFY_WITH_TIMEOUT(barText(mw).contains(QStringLiteral("'bg2.txt' was changed by another program")), 3000);
}

// The bar on screen names the old path in its reloadPath; Reload must read
// the renamed file.
void TestS2Rename::shownReloadBarFollowsTheNewPath()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("r.txt"), "v1\n"));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    Editor *editor = mw.openFile(tmp.filePath("r.txt"));
    QVERIFY(editor);
    QTest::qWait(1100);
    QVERIFY(regression::writeBytes(tmp.filePath("r.txt"), "v2\n"));
    QTRY_VERIFY_WITH_TIMEOUT(barText(mw).contains(QStringLiteral("changed by another program")), 5000);
    UiScript script;
    QVERIFY(renameVia(mw, script, tmp.filePath("r.txt"), QStringLiteral("r2.txt")));
    QTRY_COMPARE_WITH_TIMEOUT(editor->document()->filePath(), tmp.filePath("r2.txt"), 5000);
    QPushButton *reload = barButton(mw, QStringLiteral("Reload"));
    QVERIFY(reload);
    reload->click();
    QTRY_COMPARE(editor->toPlainText(), QStringLiteral("v2\n"));
}

// R1-7: the own-save record moves with the path, so the save's own watcher
// echo on the new path is not taken for an external change.
void TestS2Rename::renameRightAfterSaveShowsNoReloadBar()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("s.txt"), "v1\n"));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    Editor *editor = mw.openFile(tmp.filePath("s.txt"));
    QVERIFY(editor);
    editor->setFocus();
    QTest::keyClicks(editor, QStringLiteral("edit"));
    QVERIFY(invokeSlot(mw, "saveFile"));
    UiScript script;
    QVERIFY(renameVia(mw, script, tmp.filePath("s.txt"), QStringLiteral("s2.txt")));
    QTRY_COMPARE_WITH_TIMEOUT(editor->document()->filePath(), tmp.filePath("s2.txt"), 5000);
    QTest::qWait(1200);
    QVERIFY2(barText(mw).isEmpty(), qPrintable(barText(mw)));
}

void TestS2Rename::recentFilesEntryReplacedInPlace()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("first.txt")));
    QVERIFY(makeFile(tmp.filePath("second.txt")));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    QVERIFY(mw.openFile(tmp.filePath("first.txt")));
    QVERIFY(mw.openFile(tmp.filePath("second.txt")));
    const QStringList before = DocumentManager::instance().recentFiles();
    QCOMPARE(before.indexOf(tmp.filePath("first.txt")), 1);
    UiScript script;
    QVERIFY(renameVia(mw, script, tmp.filePath("first.txt"), QStringLiteral("renamed.txt")));
    QTRY_VERIFY_WITH_TIMEOUT(exists(tmp.filePath("renamed.txt")), 5000);
    QStringList expected = before;
    expected[1] = tmp.filePath("renamed.txt");
    QTRY_COMPARE(DocumentManager::instance().recentFiles(), expected);
}

// §3.4: session.json carries the new path right after the rename, without
// waiting for the autosave tick.
void TestS2Rename::sessionNamesTheNewPathAtOnce()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("sess.txt")));
    MainWindow::setSessionAutosaveIntervalForTest(600000);
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    QVERIFY(mw.openFile(tmp.filePath("sess.txt")));
    mw.setSessionAutosaveEnabled(true);
    UiScript script;
    QVERIFY(renameVia(mw, script, tmp.filePath("sess.txt"), QStringLiteral("sess2.txt")));
    QTRY_VERIFY_WITH_TIMEOUT(exists(tmp.filePath("sess2.txt")), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(regression::readBytes(sessionFile()).contains(tmp.filePath("sess2.txt").toUtf8()), 3000);
    QVERIFY(!regression::readBytes(sessionFile()).contains(tmp.filePath("sess.txt").toUtf8() + '"'));
    mw.setSessionAutosaveEnabled(false);
    MainWindow::setSessionAutosaveIntervalForTest(5000);
}

void TestS2Rename::previewTabStaysAPreview()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("p.txt")));
    QVERIFY(makeFile(tmp.filePath("q.txt")));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    const QModelIndex index = waitIndex(mw, tmp.filePath("p.txt"));
    QTest::mouseClick(treeOf(mw)->viewport(), Qt::LeftButton, {}, treeOf(mw)->visualRect(index).center());
    Editor *editor = nullptr;
    QTRY_VERIFY_WITH_TIMEOUT((editor = editorFor(mw, tmp.filePath("p.txt"))) && editor->isPreviewTab(), 5000);
    UiScript script;
    QVERIFY(renameVia(mw, script, tmp.filePath("p.txt"), QStringLiteral("p2.txt")));
    QTRY_COMPARE_WITH_TIMEOUT(editor->document()->filePath(), tmp.filePath("p2.txt"), 5000);
    QVERIFY(editor->isPreviewTab());
    QVERIFY(!DocumentManager::instance().recentFiles().contains(tmp.filePath("p2.txt")));
}

// The documents under a renamed folder are spread over both panes; every view
// in pane 1 and pane 2 follows. (One Document cannot show in two views since
// Clone was removed in 166cc69, so this is how both panes are reached.)
void TestS2Rename::documentsInBothPanesUpdate()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("d/left.txt")));
    QVERIFY(makeFile(tmp.filePath("d/right.txt")));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    Editor *left = mw.openFile(tmp.filePath("d/left.txt"));
    Editor *right = mw.openFile(tmp.filePath("d/right.txt"));
    QVERIFY(left && right);
    QVERIFY(invokeSlot(mw, "moveToOtherView"));
    TabWidget *pane2 = secondPane(mw);
    QVERIFY(pane2 && pane2->indexOf(right) >= 0);
    UiScript script;
    QVERIFY(renameVia(mw, script, tmp.filePath("d"), QStringLiteral("e")));
    QTRY_COMPARE_WITH_TIMEOUT(right->document()->filePath(), tmp.filePath("e/right.txt"), 5000);
    QCOMPARE(left->document()->filePath(), tmp.filePath("e/left.txt"));
    QCOMPARE(pane2->tabText(pane2->indexOf(right)), QStringLiteral("right.txt"));
    QCOMPARE(mw.tabWidget()->tabText(mw.tabWidget()->indexOf(left)), QStringLiteral("left.txt"));
}

// C2: the target exists; nothing on disk or in any tab changes.
void TestS2Rename::refusalLeavesEveryTabUnchanged()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("a.txt"), "a\n"));
    QVERIFY(makeFile(tmp.filePath("b.txt"), "b\n"));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    Editor *a = mw.openFile(tmp.filePath("a.txt"));
    Editor *b = mw.openFile(tmp.filePath("b.txt"));
    QVERIFY(a && b);
    UiScript script;
    BoxSeen box;
    QVERIFY(runEntry(mw, script, tmp.filePath("a.txt"), QStringLiteral("fileOpRename"),
                     {answerName(QStringLiteral("b.txt")), answerBox(QStringLiteral("OK"), &box)}));
    QCOMPARE(box.text, QStringLiteral("'b.txt' already exists."));
    QCOMPARE(a->document()->filePath(), tmp.filePath("a.txt"));
    QCOMPARE(b->document()->filePath(), tmp.filePath("b.txt"));
    QCOMPARE(regression::readBytes(tmp.filePath("b.txt")), QByteArray("b\n"));
    QCOMPARE(tabTextOf(a), QStringLiteral("a.txt"));
}

int main(int argc, char *argv[])
{
    if (argc == 4 && qstrcmp(argv[1], "--fake-lsp-e2") == 0)
        return runE2FakeServer(QString::fromLocal8Bit(argv[2]), QString::fromLocal8Bit(argv[3]));
    QApplication app(argc, argv);
    isolateFromUserData();
    TestS2Rename tc;
    return QTest::qExec(&tc, argc, argv) == 0 ? 0 : 1;
}
