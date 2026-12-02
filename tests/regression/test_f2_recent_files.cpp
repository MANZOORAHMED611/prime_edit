// F2 (spec 2026-12-02-folder-pane.md, sections 3.3 and 6): the recent-files
// policy of DocumentManager::openDocument. A preview open must not push real
// entries out of Open Recent; the file is recorded later, when it is pinned.
#include "support.h"

#include "core/documentmanager.h"
#include "ui/mainwindow.h"

class TestF2RecentFiles : public QObject
{
    Q_OBJECT

private slots:
    void dontRecordLeavesRecentListUnchanged();
    void defaultStillRecords();
    void openFileQuietlyPassesThePolicy();
};

void TestF2RecentFiles::dontRecordLeavesRecentListUnchanged()
{
    regression::TempDir dir;
    const QString path = dir.filePath(QStringLiteral("preview.txt"));
    QVERIFY(regression::writeBytes(path, "x\n"));
    DocumentManager &manager = DocumentManager::instance();
    const QStringList before = manager.recentFiles();
    QSignalSpy changed(&manager, &DocumentManager::recentFilesChanged);

    Document *doc = manager.openDocument(path, RecentFilesPolicy::DontRecord);
    QVERIFY(doc);
    QCOMPARE(manager.recentFiles(), before);
    QCOMPARE(changed.count(), 0);

    manager.addRecentFile(path);  // what pinning does later
    QCOMPARE(manager.recentFiles().first(), path);
    manager.closeDocument(doc, true);
}

void TestF2RecentFiles::defaultStillRecords()
{
    regression::TempDir dir;
    const QString path = dir.filePath(QStringLiteral("normal.txt"));
    QVERIFY(regression::writeBytes(path, "x\n"));
    DocumentManager &manager = DocumentManager::instance();
    Document *doc = manager.openDocument(path);
    QVERIFY(doc);
    QCOMPARE(manager.recentFiles().first(), path);
    manager.closeDocument(doc, true);
}

void TestF2RecentFiles::openFileQuietlyPassesThePolicy()
{
    regression::TempDir dir;
    const QString preview = dir.filePath(QStringLiteral("p.txt"));
    const QString normal = dir.filePath(QStringLiteral("n.txt"));
    QVERIFY(regression::writeBytes(preview, "p\n") && regression::writeBytes(normal, "n\n"));
    MainWindow window;
    DocumentManager &manager = DocumentManager::instance();
    const QStringList before = manager.recentFiles();
    QString error;
    QVERIFY2(window.openFileQuietly(preview, &error, nullptr, RecentFilesPolicy::DontRecord),
             qPrintable(error));
    QCOMPARE(manager.recentFiles(), before);
    QVERIFY2(window.openFileQuietly(normal, &error), qPrintable(error));
    QCOMPARE(manager.recentFiles().first(), normal);
    QVERIFY(!manager.recentFiles().contains(preview));
}

PRIMEEDIT_REGRESSION_MAIN(TestF2RecentFiles)
#include "test_f2_recent_files.moc"
