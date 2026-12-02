// T4 (spec 2026-12-02-folder-pane-stage2, §3.5; C1, C5, C7, C8): Move to
// Trash from the folder pane, its confirmation, and the tab rule. Every case
// asserts the Trash isolation of test_s2_ui.h before anything is trashed: the
// fixtures, TMPDIR and the working directory are inside the scratch HOME, and
// so is the home Trash Qt uses here ($HOME/.qttest/share/Trash).
#include "test_s2_ui.h"

#include <QStatusBar>

using namespace s2ui;

namespace {

bool invokeSlot(MainWindow &mw, const char *slot)
{
    return QMetaObject::invokeMethod(&mw, slot, Qt::DirectConnection);
}

// Trashes path through the menu, pressing buttonText in the confirmation.
bool trashVia(MainWindow &mw, UiScript &script, const QString &path, const QString &buttonText, BoxSeen *seen)
{
    return runEntry(mw, script, path, QStringLiteral("fileOpTrash"), {answerBox(buttonText, seen)});
}

void typeInto(Editor *editor, const QString &text)
{
    editor->setFocus();
    QTest::keyClicks(editor, text);
}

const QString kMove = QStringLiteral("Move to Trash");

// Puts a regular file where the scratch home Trash goes, and restores the
// folder however the case ends, so a failed case leaves no blocker behind.
struct TrashBlocker {
    explicit TrashBlocker(const QString &trash) : path(trash), aside(trash + QStringLiteral(".aside"))
    {
        if (QFileInfo::exists(path) && !QDir().rename(path, aside)) return;
        ok = regression::writeBytes(path, "not a folder\n");
    }
    ~TrashBlocker()
    {
        if (QFileInfo(path).isFile()) QFile::remove(path);  // the stand-in, never a Trash
        if (QFileInfo::exists(aside)) QDir().rename(aside, path);
    }
    QString path;
    QString aside;
    bool ok = false;
};

} // namespace

class TestS2Trash : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cancelChangesNothing();
    void fileWithNoTabAndFileWithACleanTab();
    void cleanDocumentsInBothPanesClose();
    void modifiedTabStaysMarkedMissing();
    void folderCountUnsavedLineAndTabRule();
    void saveAfterAFolderTrash();
    void fileOpenedThroughASymlinkedPath();
    void linkToAFolderLeavesTheTarget();
    void hardLinkedDocumentIsUntouched();
    void noUsableTrashLeavesEverything();
};

void TestS2Trash::initTestCase()
{
    prepareScratchData();
    QVERIFY2(insideHome(QDir::currentPath()), "the suite must start inside its scratch HOME");
}

void TestS2Trash::cancelChangesNothing()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("c.txt")));
    S2UI_ASSERT_TRASH_ISOLATION(tmp.filePath("c.txt"));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    Editor *editor = mw.openFile(tmp.filePath("c.txt"));
    UiScript script;
    BoxSeen box;
    QVERIFY(trashVia(mw, script, tmp.filePath("c.txt"), QStringLiteral("Cancel"), &box));
    QCOMPARE(box.text, QStringLiteral("Move 'c.txt' to the Trash?"));
    QTest::qWait(200);
    QVERIFY(exists(tmp.filePath("c.txt")));
    QCOMPARE(editorFor(mw, tmp.filePath("c.txt")), editor);
}

void TestS2Trash::fileWithNoTabAndFileWithACleanTab()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("loose.txt"), "loose\n"));
    QVERIFY(makeFile(tmp.filePath("open.txt"), "open\n"));
    S2UI_ASSERT_TRASH_ISOLATION(tmp.filePath("loose.txt"));
    const QString trash = FileOps::resolveTrash(tmp.filePath("loose.txt"));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    QVERIFY(mw.openFile(tmp.filePath("open.txt")));
    UiScript script;
    QVERIFY(trashVia(mw, script, tmp.filePath("loose.txt"), kMove, nullptr));
    QTRY_VERIFY2_WITH_TIMEOUT(!exists(tmp.filePath("loose.txt")), qPrintable(script.unexpected.join('\n')), 5000);
    QCOMPARE(regression::readBytes(trashedCopy(trash, "loose.txt")), QByteArray("loose\n"));  // C8
    QVERIFY(QFileInfo(trash + "/info/loose.txt.trashinfo").isFile());
    QVERIFY(trashVia(mw, script, tmp.filePath("open.txt"), kMove, nullptr));
    QTRY_VERIFY_WITH_TIMEOUT(!editorFor(mw, tmp.filePath("open.txt")), 5000);
    QCOMPARE(regression::readBytes(trashedCopy(trash, "open.txt")), QByteArray("open\n"));
    QVERIFY2(script.unexpected.isEmpty(), qPrintable(script.unexpected.join('\n')));
}

// R1-10: the views of a trashed folder's documents in pane 1 and pane 2 all
// close, and pane 2 is left consistent (unsplit once empty).
void TestS2Trash::cleanDocumentsInBothPanesClose()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("d/one.txt")));
    QVERIFY(makeFile(tmp.filePath("d/two.txt")));
    QVERIFY(makeFile(tmp.filePath("stay.txt")));
    S2UI_ASSERT_TRASH_ISOLATION(tmp.filePath("d"));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    QVERIFY(mw.openFile(tmp.filePath("stay.txt")));
    QVERIFY(mw.openFile(tmp.filePath("d/one.txt")));
    Editor *two = mw.openFile(tmp.filePath("d/two.txt"));
    QVERIFY(two);
    QVERIFY(invokeSlot(mw, "moveToOtherView"));
    QVERIFY(secondPane(mw) && secondPane(mw)->indexOf(two) >= 0);
    UiScript script;
    QVERIFY(trashVia(mw, script, tmp.filePath("d"), kMove, nullptr));
    QTRY_VERIFY_WITH_TIMEOUT(!editorFor(mw, tmp.filePath("d/two.txt")), 5000);
    QVERIFY(!editorFor(mw, tmp.filePath("d/one.txt")));
    QVERIFY(!mw.isSplit());
    QVERIFY(editorFor(mw, tmp.filePath("stay.txt")));
    QVERIFY(mw.currentEditor());
    QTest::qWait(100);
    QVERIFY2(script.unexpected.isEmpty(), qPrintable(script.unexpected.join('\n')));
}

// C5: the tab stays with its text, marked missing and modified, unwatched.
void TestS2Trash::modifiedTabStaysMarkedMissing()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("m.txt"), "disk\n"));
    S2UI_ASSERT_TRASH_ISOLATION(tmp.filePath("m.txt"));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    Editor *editor = mw.openFile(tmp.filePath("m.txt"));
    QVERIFY(editor);
    typeInto(editor, QStringLiteral("mine"));
    const QString text = editor->toPlainText();
    UiScript script;
    BoxSeen box;
    QVERIFY(trashVia(mw, script, tmp.filePath("m.txt"), kMove, &box));
    QVERIFY(box.text.contains(QStringLiteral("1 open file(s) have unsaved changes. Their tabs stay open.")));
    QTRY_VERIFY_WITH_TIMEOUT(!exists(tmp.filePath("m.txt")), 5000);
    QCOMPARE(editorFor(mw, tmp.filePath("m.txt")), editor);
    QCOMPARE(editor->toPlainText(), text);
    QVERIFY(editor->document()->isMissingOnDisk());
    QVERIFY(editor->document()->isModified());
    QVERIFY(!DocumentManager::instance().watchedFiles().contains(tmp.filePath("m.txt")));
    QTRY_COMPARE(barText(mw), QStringLiteral("'m.txt' was moved to the Trash. Its tab stays open with your "
                                             "unsaved changes; Save writes it back."));
}

void TestS2Trash::folderCountUnsavedLineAndTabRule()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("f/clean.txt")));
    QVERIFY(makeFile(tmp.filePath("f/edited.txt")));
    QVERIFY(makeFile(tmp.filePath("f/.dot")));
    S2UI_ASSERT_TRASH_ISOLATION(tmp.filePath("f"));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    QVERIFY(mw.openFile(tmp.filePath("f/clean.txt")));
    Editor *edited = mw.openFile(tmp.filePath("f/edited.txt"));
    QVERIFY(edited);
    typeInto(edited, QStringLiteral("x"));
    UiScript script;
    BoxSeen box;
    QVERIFY(trashVia(mw, script, tmp.filePath("f"), kMove, &box));
    QCOMPARE(box.text, QStringLiteral("Move the folder 'f' and the 3 items in it to the Trash?\n\n"
                                      "1 open file(s) have unsaved changes. Their tabs stay open."));
    QTRY_VERIFY_WITH_TIMEOUT(!exists(tmp.filePath("f")), 5000);
    QVERIFY(!editorFor(mw, tmp.filePath("f/clean.txt")));
    QCOMPARE(editorFor(mw, tmp.filePath("f/edited.txt")), edited);
    QVERIFY(edited->document()->isMissingOnDisk());
    QTRY_COMPARE(barText(mw), QStringLiteral("'edited.txt' was moved to the Trash. Its tab stays open with your "
                                             "unsaved changes; use Save As to keep them."));
}

// R1-5: Save fails while the folder is gone and keeps the text; once the
// folder is back, Save writes, and the watch follows the new file.
void TestS2Trash::saveAfterAFolderTrash()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("g/doc.txt"), "disk\n"));
    S2UI_ASSERT_TRASH_ISOLATION(tmp.filePath("g"));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    Editor *editor = mw.openFile(tmp.filePath("g/doc.txt"));
    QVERIFY(editor);
    typeInto(editor, QStringLiteral("kept "));
    const QString text = editor->toPlainText();
    UiScript script;
    QVERIFY(trashVia(mw, script, tmp.filePath("g"), kMove, nullptr));
    QTRY_VERIFY_WITH_TIMEOUT(!exists(tmp.filePath("g")), 5000);

    BoxSeen failure;
    script.add(answerBox(QStringLiteral("OK"), &failure));
    QVERIFY(invokeSlot(mw, "saveFile"));
    QTRY_VERIFY_WITH_TIMEOUT(script.done(), 5000);
    QVERIFY2(!failure.text.isEmpty(), "no save failure was reported");
    QCOMPARE(editor->toPlainText(), text);
    QVERIFY(editor->document()->isModified());

    QVERIFY(QDir().mkpath(tmp.filePath("g")));
    QVERIFY(invokeSlot(mw, "saveFile"));
    QCOMPARE(regression::readBytes(tmp.filePath("g/doc.txt")), text.toUtf8());
    QVERIFY(!editor->document()->isMissingOnDisk());
    QVERIFY(!editor->document()->isModified());
    QTest::qWait(1100);
    QVERIFY(regression::writeBytes(tmp.filePath("g/doc.txt"), "external\n"));
    QTRY_VERIFY_WITH_TIMEOUT(barText(mw).contains(QStringLiteral("changed by another program")), 5000);
}

// R1-2: opened as root/link/x.txt, trashed through the pane's real path.
void TestS2Trash::fileOpenedThroughASymlinkedPath()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("real/x.txt")));
    QVERIFY(QFile::link(tmp.filePath("real"), tmp.filePath("link")));
    S2UI_ASSERT_TRASH_ISOLATION(tmp.filePath("real/x.txt"));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    QVERIFY(mw.openFile(tmp.filePath("link/x.txt")));
    UiScript script;
    QVERIFY(trashVia(mw, script, tmp.filePath("real/x.txt"), kMove, nullptr));
    QTRY_VERIFY_WITH_TIMEOUT(!exists(tmp.filePath("real/x.txt")), 5000);
    QTRY_VERIFY(!editorFor(mw, tmp.filePath("link/x.txt")));
}

// R1-12: a link gets its own text, with no count; only the link moves.
void TestS2Trash::linkToAFolderLeavesTheTarget()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("target/y.txt")));
    QVERIFY(QFile::link(tmp.filePath("target"), tmp.filePath("lnk")));
    S2UI_ASSERT_TRASH_ISOLATION(tmp.filePath("lnk"));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    Editor *y = mw.openFile(tmp.filePath("target/y.txt"));
    QVERIFY(y);
    UiScript script;
    BoxSeen box;
    QVERIFY(trashVia(mw, script, tmp.filePath("lnk"), kMove, &box));
    QCOMPARE(box.text, QStringLiteral("Move the link 'lnk' to the Trash? Its target is not touched."));
    QTRY_VERIFY_WITH_TIMEOUT(!exists(tmp.filePath("lnk")), 5000);
    QVERIFY(QFileInfo(tmp.filePath("target/y.txt")).isFile());
    QCOMPARE(editorFor(mw, tmp.filePath("target/y.txt")), y);
    QVERIFY(!y->document()->isMissingOnDisk());
}

// G-1: b.txt is another hard link to a.txt's file. Trashing a.txt leaves the
// tab of b.txt, whose own path still exists, completely untouched.
void TestS2Trash::hardLinkedDocumentIsUntouched()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("a.txt"), "shared\n"));
    QCOMPARE(::link(QFile::encodeName(tmp.filePath("a.txt")).constData(),
                    QFile::encodeName(tmp.filePath("b.txt")).constData()), 0);
    S2UI_ASSERT_TRASH_ISOLATION(tmp.filePath("a.txt"));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    Editor *clean = mw.openFile(tmp.filePath("b.txt"));
    QVERIFY(clean);
    UiScript script;
    QVERIFY(trashVia(mw, script, tmp.filePath("a.txt"), kMove, nullptr));
    QTRY_VERIFY_WITH_TIMEOUT(!exists(tmp.filePath("a.txt")), 5000);
    QTest::qWait(300);
    QCOMPARE(editorFor(mw, tmp.filePath("b.txt")), clean);
    QVERIFY(!clean->document()->isMissingOnDisk());
    QVERIFY(!clean->document()->isModified());
    QVERIFY(DocumentManager::instance().watchedFiles().contains(tmp.filePath("b.txt")));
}

// R1-1: the home Trash is a regular file, so there is no usable Trash. The
// item, its tab and the tree stay as they were, and the user is told that
// PrimeEdit never deletes permanently.
void TestS2Trash::noUsableTrashLeavesEverything()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("n.txt"), "n\n"));
    S2UI_ASSERT_TRASH_ISOLATION(tmp.filePath("n.txt"));
    const QString trash = FileOps::resolveTrash(tmp.filePath("n.txt"));
    QVERIFY(insideHome(QFileInfo(trash).absolutePath()));
    TrashBlocker blocker(trash);
    QVERIFY(blocker.ok);
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    Editor *editor = mw.openFile(tmp.filePath("n.txt"));
    QVERIFY(editor);
    UiScript script;
    BoxSeen failure;
    QVERIFY(runEntry(mw, script, tmp.filePath("n.txt"), QStringLiteral("fileOpTrash"),
                     {answerBox(kMove), answerBox(QStringLiteral("OK"), &failure)}));
    QVERIFY(failure.text.contains(QStringLiteral("PrimeEdit never deletes files permanently")));
    QCOMPARE(failure.format, Qt::PlainText);
    QCOMPARE(regression::readBytes(tmp.filePath("n.txt")), QByteArray("n\n"));
    QCOMPARE(editorFor(mw, tmp.filePath("n.txt")), editor);
    QVERIFY(!editor->document()->isMissingOnDisk());
    QVERIFY(modelOf(mw)->index(tmp.filePath("n.txt")).isValid());
}

PRIMEEDIT_REGRESSION_MAIN(TestS2Trash)

#include "test_s2_trash.moc"
