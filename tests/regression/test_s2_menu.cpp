// T2 and T6 (spec 2026-12-02-folder-pane-stage2, §3.1, §3.3, §3.7; C2, C7):
// the folder pane's context menu, F2 and Delete in the tree against the
// editor, the name dialog, and the path, folder and search entries.
#include "test_s2_ui.h"

#include "ui/searchdialog.h"

#include <QClipboard>
#include <QDesktopServices>
#include <QStatusBar>
#include <QTabWidget>

using namespace s2ui;

namespace {

// QDesktopServices::setUrlHandler("file") target: records each URL instead
// of starting a file manager.
class UrlCatcher : public QObject
{
    Q_OBJECT
public:
    QList<QUrl> urls;
public slots:
    void handle(const QUrl &url) { urls << url; }
};

QStringList entryTexts(MainWindow &mw, UiScript &script, const QString &path)
{
    QStringList texts;
    script.add(pickEntry(QString(), &texts));
    if (!rightClick(mw, path) || !QTest::qWaitFor([&]() { return script.done(); }, 5000)) return {};
    QTest::qWait(50);  // the menu closes
    return texts;
}

} // namespace

class TestS2Menu : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanup();
    // T2
    void entriesForFileFolderAndEmptyArea();
    void f2InTheTreeOpensRename();
    void f2InTheEditorRunsRenameSymbol();
    void deleteInTheTreeOpensTheTrashDialog();
    void deleteInTheEditorDeletesText();
    void newFileOpensAPinnedTab();
    void newFolderGoesInsideTheFolder();
    void invalidNameKeepsTheDialogOpen();
    void existingNameShowsTheMessageAndChangesNothing();
    void newDotFileShowsTheHiddenNote();
    // T6
    void copyPathAndRelativePath();
    void openContainingFolderAndFileManager();
    void findInFilesSetsTheDirectory();
};

void TestS2Menu::initTestCase()
{
    prepareScratchData();
}

void TestS2Menu::cleanup()
{
    QDesktopServices::unsetUrlHandler(QStringLiteral("file"));
}

void TestS2Menu::entriesForFileFolderAndEmptyArea()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("sub/a.txt")));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    UiScript script;
    const QStringList file = {"Open", "New File...", "New Folder...", "Rename...\tF2", "Move to Trash...\tDelete",
                              "Copy Path", "Copy Relative Path", "Open Containing Folder", "Find in Files..."};
    const QStringList folder = {"New File...", "New Folder...", "Rename...\tF2", "Move to Trash...\tDelete",
                                "Copy Path", "Copy Relative Path", "Open in File Manager", "Find in Files..."};
    const QStringList root = {"New File...", "New Folder...", "Copy Path", "Open in File Manager",
                              "Find in Files...", "Refresh"};
    QCOMPARE(entryTexts(mw, script, tmp.filePath("sub")), folder);
    QCOMPARE(entryTexts(mw, script, tmp.filePath("sub/a.txt")), file);
    QCOMPARE(entryTexts(mw, script, QString()), root);
    // The menu acts on the visible selection: the item was selected first.
    QCOMPARE(modelOf(mw)->filePath(treeOf(mw)->currentIndex()), tmp.filePath("sub/a.txt"));
    QVERIFY2(script.unexpected.isEmpty(), qPrintable(script.unexpected.join('\n')));
}

// R1-6: a QAction F2 would be ambiguous with Rename Symbol; the tree's event
// filter takes F2 while the tree has focus.
void TestS2Menu::f2InTheTreeOpensRename()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("notes.txt")));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    QVERIFY(mw.openFile(tmp.filePath("notes.txt")));
    QVERIFY(selectInTree(mw, tmp.filePath("notes.txt")));
    UiScript script;
    NameDialogSeen seen;
    script.add(answerName(QString(), &seen));
    QTest::keyClick(treeOf(mw), Qt::Key_F2);
    QTRY_VERIFY_WITH_TIMEOUT(script.done(), 5000);
    QCOMPARE(seen.title, QStringLiteral("Rename"));
    QCOMPARE(seen.initial, QStringLiteral("notes.txt"));
    QCOMPARE(seen.selected, QStringLiteral("notes"));  // the base name
    QTest::qWait(100);
    QVERIFY2(script.unexpected.isEmpty(), qPrintable(script.unexpected.join('\n')));
    QVERIFY(exists(tmp.filePath("notes.txt")));
}

void TestS2Menu::f2InTheEditorRunsRenameSymbol()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("code.txt"), "word\n"));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    Editor *editor = mw.openFile(tmp.filePath("code.txt"));
    QVERIFY(editor);
    editor->setFocus();
    QTRY_VERIFY(editor->hasFocus());
    UiScript script;
    NameDialogSeen seen;
    script.add(answerName(QString(), &seen));
    QTest::keyClick(editor, Qt::Key_F2);
    QTRY_VERIFY_WITH_TIMEOUT(script.done(), 5000);
    QCOMPARE(seen.title, QStringLiteral("Rename Symbol"));
}

void TestS2Menu::deleteInTheTreeOpensTheTrashDialog()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("keep.txt")));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    QVERIFY(selectInTree(mw, tmp.filePath("keep.txt")));
    UiScript script;
    BoxSeen box;
    script.add(answerBox(QStringLiteral("Cancel"), &box));
    QTest::keyClick(treeOf(mw), Qt::Key_Delete);
    QTRY_VERIFY_WITH_TIMEOUT(script.done(), 5000);
    QCOMPARE(box.text, QStringLiteral("Move 'keep.txt' to the Trash?"));
    QCOMPARE(box.defaultButton, QStringLiteral("Move to Trash"));
    QCOMPARE(box.format, Qt::PlainText);  // C7
    QTest::qWait(100);
    QVERIFY(exists(tmp.filePath("keep.txt")));
}

void TestS2Menu::deleteInTheEditorDeletesText()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("text.txt"), "abc\n"));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    QVERIFY(selectInTree(mw, tmp.filePath("text.txt")));
    Editor *editor = mw.openFile(tmp.filePath("text.txt"));
    QVERIFY(editor);
    editor->setFocus();
    QTRY_VERIFY(editor->hasFocus());
    UiScript script;
    QTest::keyClick(editor, Qt::Key_Delete);
    QTest::qWait(200);
    QVERIFY2(script.unexpected.isEmpty(), qPrintable(script.unexpected.join('\n')));
    QCOMPARE(editor->toPlainText(), QStringLiteral("bc\n"));
    QVERIFY(exists(tmp.filePath("text.txt")));
}

void TestS2Menu::newFileOpensAPinnedTab()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("dir/old.txt")));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    UiScript script;
    // New on a file creates the item in that file's folder.
    QVERIFY(runEntry(mw, script, tmp.filePath("dir/old.txt"), QStringLiteral("fileOpNewFile"),
                     {answerName(QStringLiteral("new.txt"))}));
    const QString created = tmp.filePath("dir/new.txt");
    QTRY_VERIFY_WITH_TIMEOUT(editorFor(mw, created), 5000);
    QVERIFY(QFileInfo(created).isFile());
    QCOMPARE(QFileInfo(created).size(), 0);
    QVERIFY(!editorFor(mw, created)->isPreviewTab());
    QCOMPARE(mw.currentEditor(), editorFor(mw, created));
    QVERIFY2(script.unexpected.isEmpty(), qPrintable(script.unexpected.join('\n')));
}

void TestS2Menu::newFolderGoesInsideTheFolder()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("dir/a.txt")));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    UiScript script;
    QVERIFY(runEntry(mw, script, tmp.filePath("dir"), QStringLiteral("fileOpNewFolder"),
                     {answerName(QStringLiteral("inner"))}));
    const QString created = tmp.filePath("dir/inner");
    QTRY_VERIFY_WITH_TIMEOUT(QFileInfo(created).isDir(), 5000);
    // Selected and expanded in the tree.
    QTRY_COMPARE(modelOf(mw)->filePath(treeOf(mw)->currentIndex()), created);
    QTRY_VERIFY(treeOf(mw)->isExpanded(modelOf(mw)->index(created)));
}

void TestS2Menu::invalidNameKeepsTheDialogOpen()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("a.txt")));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    UiScript script;
    NameDialogSeen seen;
    QVERIFY(runEntry(mw, script, QString(), QStringLiteral("fileOpNewFile"),
                     {answerName(QStringLiteral("x/y")), expectStillOpen(&seen)}));
    QTest::qWait(100);
    QVERIFY(seen.stayedOpen);
    QVERIFY2(!seen.error.isEmpty(), "no reason under the field");
    QVERIFY(!exists(tmp.filePath("x")));
    QCOMPARE(QDir(tmp.path()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden),
             QStringList{QStringLiteral("a.txt")});
}

// C2: EEXIST is reported, and the existing file keeps its bytes.
void TestS2Menu::existingNameShowsTheMessageAndChangesNothing()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("taken.txt"), "precious\n"));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    UiScript script;
    BoxSeen box;
    QVERIFY(runEntry(mw, script, QString(), QStringLiteral("fileOpNewFile"),
                     {answerName(QStringLiteral("taken.txt")), answerBox(QStringLiteral("OK"), &box)}));
    QCOMPARE(box.text, QStringLiteral("'taken.txt' already exists."));
    QCOMPARE(box.format, Qt::PlainText);
    QCOMPARE(regression::readBytes(tmp.filePath("taken.txt")), QByteArray("precious\n"));
    QVERIFY(!editorFor(mw, tmp.filePath("taken.txt")));
}

void TestS2Menu::newDotFileShowsTheHiddenNote()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("a.txt")));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    UiScript script;
    QVERIFY(runEntry(mw, script, QString(), QStringLiteral("fileOpNewFile"),
                     {answerName(QStringLiteral(".env"))}));
    QTRY_VERIFY_WITH_TIMEOUT(QFileInfo(tmp.filePath(".env")).isFile(), 5000);
    QTRY_COMPARE(mw.statusBar()->currentMessage(),
                 QStringLiteral("'.env' was created; it is hidden by the filter or as a dot file."));
}

void TestS2Menu::copyPathAndRelativePath()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("sub/x.txt")));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    UiScript script;
    QVERIFY(runEntry(mw, script, tmp.filePath("sub/x.txt"), QStringLiteral("fileOpCopyPath")));
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), tmp.filePath("sub/x.txt"));
    QVERIFY(runEntry(mw, script, tmp.filePath("sub/x.txt"), QStringLiteral("fileOpCopyRelativePath")));
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("sub/x.txt"));
    QVERIFY(runEntry(mw, script, tmp.filePath("sub"), QStringLiteral("fileOpCopyRelativePath")));
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("sub"));
    QVERIFY(runEntry(mw, script, QString(), QStringLiteral("fileOpCopyPath")));
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), tmp.path());
}

void TestS2Menu::openContainingFolderAndFileManager()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("sub/x.txt")));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    UrlCatcher catcher;
    QDesktopServices::setUrlHandler(QStringLiteral("file"), &catcher, "handle");
    UiScript script;
    QVERIFY(runEntry(mw, script, tmp.filePath("sub/x.txt"), QStringLiteral("fileOpOpenContainingFolder")));
    QTRY_COMPARE(catcher.urls.size(), 1);
    QCOMPARE(catcher.urls.last(), QUrl::fromLocalFile(tmp.filePath("sub")));
    QVERIFY(runEntry(mw, script, tmp.filePath("sub"), QStringLiteral("fileOpOpenInFileManager")));
    QTRY_COMPARE(catcher.urls.size(), 2);
    QCOMPARE(catcher.urls.last(), QUrl::fromLocalFile(tmp.filePath("sub")));
    QVERIFY(runEntry(mw, script, QString(), QStringLiteral("fileOpOpenInFileManager")));
    QTRY_COMPARE(catcher.urls.size(), 3);
    QCOMPARE(catcher.urls.last(), QUrl::fromLocalFile(tmp.path()));
}

void TestS2Menu::findInFilesSetsTheDirectory()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("sub/x.txt")));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    UiScript script;
    QVERIFY(runEntry(mw, script, tmp.filePath("sub"), QStringLiteral("fileOpFindInFiles")));
    SearchDialog *dialog = nullptr;
    QTRY_VERIFY_WITH_TIMEOUT((dialog = mw.findChild<SearchDialog *>()) && dialog->isVisible(), 5000);
    QCOMPARE(dialog->directory(), tmp.filePath("sub"));
    QCOMPARE(dialog->findChild<QTabWidget *>()->currentIndex(), 2);  // Find in Files
    dialog->setSearchText(QStringLiteral("needle"));
    dialog->hide();
    QVERIFY(runEntry(mw, script, tmp.filePath("sub/x.txt"), QStringLiteral("fileOpFindInFiles")));
    QTRY_VERIFY(dialog->isVisible());
    QCOMPARE(dialog->directory(), tmp.filePath("sub"));  // a file: its folder
    QCOMPARE(dialog->searchText(), QStringLiteral("needle"));  // kept
}

PRIMEEDIT_REGRESSION_MAIN(TestS2Menu)

#include "test_s2_menu.moc"
