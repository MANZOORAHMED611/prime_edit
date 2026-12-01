// D2 suite, first half: session and draft restore.
// Item 1: a session entry whose file is missing applied its bookmarks and
// folds to the previous tab (bookmarks toggle, so that tab lost its own), and
// every missing file raised its own modal box at startup.
#include "test_d2_session_files.h"

using namespace d2;

namespace {

QJsonObject sessionEntry(const QString &path, const QList<int> &bookmarks)
{
    QJsonArray marks;
    for (int line : bookmarks) marks.append(line);
    return QJsonObject{{"path", path}, {"bookmarks", marks}, {"foldedRegions", QJsonArray()}};
}

bool writeSession(const QList<QJsonObject> &entries, int activeTab = 0)
{
    QJsonArray files;
    for (const QJsonObject &entry : entries) files.append(entry);
    return writeJson(dataDir() + "/session.json",
                     QJsonObject{{"files", files}, {"activeTab", activeTab}});
}

} // namespace

void TestD2SessionFiles::missingSessionFileKeepsBookmarksOnTheirOwnTab()
{
    regression::TempDir dir;
    const QString kept = dir.filePath("kept.txt");
    QVERIFY(regression::writeBytes(kept, "one\ntwo\nthree\n"));
    const QString gone = dir.filePath("gone.txt");
    QVERIFY(writeSession({sessionEntry(kept, {2}), sessionEntry(gone, {2, 3})}));

    MainWindow window;
    window.show();
    ModalCounter modals;
    Session::instance().restoreFiles(&window);

    Editor *editor = editorForFile(window, kept);
    QVERIFY(editor);
    QCOMPARE(lines(editor->bookmarks()), QStringLiteral("{2}"));
    QCOMPARE(modals.count(), 0);
}

void TestD2SessionFiles::missingSessionFilesReportedOnceWithoutModal()
{
    regression::TempDir dir;
    const QString kept = dir.filePath("kept.txt");
    QVERIFY(regression::writeBytes(kept, "one\n"));
    const QString first = dir.filePath("first-missing.txt");
    const QString second = dir.filePath("second-missing.txt");
    QVERIFY(writeSession({sessionEntry(first, {}), sessionEntry(kept, {1}), sessionEntry(second, {})}));

    MainWindow window;
    window.show();
    ModalCounter modals;
    Session::instance().restoreFiles(&window);

    QVERIFY2(modals.count() == 0, qPrintable("modal boxes: " + modals.texts().join(" | ")));
    const QString notice = notificationText(window);
    QVERIFY2(notice.contains("first-missing.txt") && notice.contains("second-missing.txt"),
             qPrintable("notice: " + notice));
    QVERIFY(editorForFile(window, kept));
    QCOMPARE(lines(editorForFile(window, kept)->bookmarks()), QStringLiteral("{1}"));
}

// Item 2: a cached draft with no "text" key restored empty text over the real
// file. It is unusable: the file opens from disk and the entry is kept.
void TestD2SessionFiles::draftWithoutTextOpensFileFromDiskAndKeepsEntry()
{
    regression::TempDir dir;
    const QString path = dir.filePath("real.txt");
    QVERIFY(regression::writeBytes(path, "on disk\n"));
    const QJsonObject entry{{"originalFilePath", path}, {"encoding", "UTF-8"}, {"title", "real.txt"}};
    const QString entryPath = draftCacheDir() + "/no-text.json";
    QVERIFY(writeJson(entryPath, entry));
    const QByteArray entryBytes = regression::readBytes(entryPath);

    MainWindow window;
    window.show();
    Session::instance().restoreDrafts(&window);

    Editor *editor = editorForFile(window, path);
    QVERIFY2(editor, "the file was not opened from disk");
    QCOMPARE(editor->toPlainText(), QStringLiteral("on disk\n"));
    QVERIFY(!editor->document()->isModified());
    QCOMPARE(regression::readBytes(entryPath), entryBytes);

    // The writer keeps the unusable entry rather than dropping it.
    QVERIFY(Session::instance().saveUnsavedDocuments(&window));
    bool kept = false;
    for (const QString &name : QDir(draftCacheDir()).entryList({"*.json"}, QDir::Files))
        kept = kept || QJsonDocument::fromJson(regression::readBytes(draftCacheDir() + "/" + name)).object() == entry;
    QVERIFY2(kept, "the entry without text was dropped from the draft cache");
}

PRIMEEDIT_REGRESSION_MAIN(TestD2SessionFiles)
