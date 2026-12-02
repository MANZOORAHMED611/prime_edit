// T6, second half: the marker refresh after F1 (Close Folder, a missing root,
// a stale finish, typechange, the repaint on clear) and the refresh on save
// with its 500 ms debounce (spec 2026-12-02-folder-pane.md, section 3.6).
#include "test_f2_gitstatus.h"

#include "core/document.h"
#include "ui/editor.h"
#include "ui/mainwindow.h"

#include <QCoreApplication>
#include <QSignalSpy>

namespace {

// Long enough for the 500 ms debounce plus the read itself.
constexpr int kSettleMs = 1500;

// Opens path in window and saves it with new text, as Ctrl+S would.
bool editAndSave(MainWindow &window, const QString &path, const QString &text)
{
    QString error;
    Editor *editor = window.openFileQuietly(path, &error);
    if (!editor)
        return false;
    editor->document()->setText(text);
    return editor->document()->save() == SaveResult::Ok;
}

// A window whose folder is repo, once its first status run has finished.
bool rootedWindow(MainWindow &window, const QString &root, const QString &count)
{
    window.setFolderRoot(root, true);
    if (!QTest::qWaitFor([&] { return statusRuns(count) == 1; }, 20000))
        return false;
    QThreadPool::globalInstance()->waitForDone();
    QTest::qWait(100);
    return true;
}

} // namespace

// Umar's F1 gate (m1): Close Folder while a read runs must not let that read
// bring the old root's markers back.
void TestF2GitStatus::closeFolderWhileReadRunsDropsResult()
{
    Repo a;
    QVERIFY(a.init({"a.txt"}) && write(a.at("ua.txt"), "u\n"));
    regression::TempDir bin;
    const QString count = bin.filePath(QStringLiteral("count"));
    ShimPath shim(bin, count, canonical(a.path));
    QVERIFY(shim.ok());

    FileExplorer explorer;
    explorer.setRootPath(a.path);
    explorer.clearRoot();
    QTRY_COMPARE_WITH_TIMEOUT(statusRuns(count), 1, 20000);
    QThreadPool::globalInstance()->waitForDone();
    QTest::qWait(200);  // deliver the queued finish from A's read
    QCOMPARE(int(delegateOf(explorer)->fileStatus(a.at("ua.txt"))), int(GitStatus::Clean));
}

// A root that is not a folder ("Folder not found") starts no read at all,
// neither when it is set nor on Refresh. A watcher that never had a future
// still holds the default one, which is canceled.
void TestF2GitStatus::missingRootStartsNoStatus()
{
    Repo r;
    QVERIFY(r.init({"a.txt"}));
    regression::TempDir bin;
    const QString count = bin.filePath(QStringLiteral("count"));
    ShimPath shim(bin, count, QStringLiteral("/nonexistent-slow-dir"));
    QVERIFY(shim.ok());

    FileExplorer explorer;
    explorer.setRootPath(r.at("missing"));
    QVERIFY(QMetaObject::invokeMethod(&explorer, "onRefresh"));
    explorer.setRootPath(r.at("a.txt"));  // a file is not a folder either
    QFutureWatcherBase *watcher = explorer.findChild<QFutureWatcherBase *>();
    QVERIFY(watcher);
    QVERIFY2(watcher->isCanceled(), "a read was started for a root that is not a folder");
    QThreadPool::globalInstance()->waitForDone();
    QTest::qWait(100);
    QCOMPARE(statusRuns(count), 0);
}

// Umar's #63 gate (m1): a finish queued for an earlier read, delivered after a
// new read started, must not call result() on the running one: that blocks
// the UI thread until the new read ends (here 3 s).
void TestF2GitStatus::staleFinishDoesNotBlockOnNewRead()
{
    Repo a;
    Repo b;
    QVERIFY(a.init({"a.txt"}) && b.init({"b.txt"}) && write(b.at("ub.txt"), "u\n"));
    regression::TempDir bin;
    const QString count = bin.filePath(QStringLiteral("count"));
    ShimPath shim(bin, count, canonical(b.path));
    QVERIFY(shim.ok());

    FileExplorer explorer;
    explorer.setRootPath(a.path);
    QThreadPool::globalInstance()->waitForDone();  // A done; its finish is queued
    explorer.setRootPath(b.path);
    QElapsedTimer timer;
    timer.start();
    QCoreApplication::processEvents();
    const qint64 ms = timer.elapsed();
    qInfo("events after the stale finish took %lld ms", ms);
    QVERIFY2(ms < 1500, qPrintable(QStringLiteral("the UI thread waited %1 ms").arg(ms)));
    QTRY_COMPARE_WITH_TIMEOUT(int(delegateOf(explorer)->fileStatus(b.at("ub.txt"))),
                              int(GitStatus::Untracked), 20000);
}

// Umar's #63 gate (m3): a file replaced by a symlink is " T"; it is a change,
// so it shows as Modified and marks its folder.
void TestF2GitStatus::typechangeIsModified()
{
    Repo r;
    QVERIFY(r.init({"sub/f.txt", "target.txt"}));
    QVERIFY(QFile::remove(r.at("sub/f.txt")));
    QVERIFY(QFile::link(r.at("target.txt"), r.at("sub/f.txt")));
    const QHash<QString, GitStatus> map = GitStatusReader::read(r.path);
    QCOMPARE(int(statusOf(map, r.at("sub/f.txt"))), int(GitStatus::Modified));
    QCOMPARE(int(statusOf(map, r.at("sub"))), int(GitStatus::Modified));
}

// Umar's #63 gate (m4): clearing the markers repaints, so the old ones do not
// stay on screen.
void TestF2GitStatus::clearingRootRepaints()
{
    Repo r;
    QVERIFY(r.init({"a.txt"}) && write(r.at("u.txt"), "u\n"));
    FileExplorer explorer;
    GitStatusDelegate *delegate = delegateOf(explorer);
    explorer.setRootPath(r.path);
    QTRY_COMPARE_WITH_TIMEOUT(int(delegate->fileStatus(r.at("u.txt"))), int(GitStatus::Untracked), 20000);
    QSignalSpy changed(delegate, &GitStatusDelegate::statusesChanged);
    explorer.clearRoot();
    QCOMPARE(changed.count(), 1);
    QCOMPARE(int(delegate->fileStatus(r.at("u.txt"))), int(GitStatus::Clean));
}

// §3.6 Refresh: saving a file under the root refreshes the markers, once for
// saves that come within 500 ms of each other.
void TestF2GitStatus::savesUnderRootAreDebounced()
{
    Repo r;
    QVERIFY(r.init({"a.txt"}));
    regression::TempDir bin;
    const QString count = bin.filePath(QStringLiteral("count"));
    ShimPath shim(bin, count, QStringLiteral("/nonexistent-slow-dir"));
    QVERIFY(shim.ok());
    MainWindow window;
    QVERIFY(rootedWindow(window, r.path, count));

    QVERIFY(editAndSave(window, r.at("a.txt"), QStringLiteral("two\n")));
    QVERIFY(editAndSave(window, r.at("a.txt"), QStringLiteral("three\n")));
    QTest::qWait(kSettleMs);
    QThreadPool::globalInstance()->waitForDone();
    QCOMPARE(statusRuns(count), 2);
    QTRY_COMPARE_WITH_TIMEOUT(int(delegateOf(*window.findChild<FileExplorer *>())->fileStatus(r.at("a.txt"))),
                              int(GitStatus::Modified), 5000);
}

// A save outside the root runs nothing, including in a sibling folder whose
// name only starts with the root's ("repo2" next to "repo").
void TestF2GitStatus::saveOutsideRootRunsNoStatus()
{
    Repo r;
    QVERIFY(r.init({"a.txt"}));
    const QString sibling = r.path + QStringLiteral("2");
    QVERIFY(QDir().mkpath(sibling));
    const QString outside = sibling + QStringLiteral("/b.txt");
    QVERIFY(write(outside, "b\n"));
    regression::TempDir bin;
    const QString count = bin.filePath(QStringLiteral("count"));
    ShimPath shim(bin, count, QStringLiteral("/nonexistent-slow-dir"));
    QVERIFY(shim.ok());
    MainWindow window;
    QVERIFY(rootedWindow(window, r.path, count));

    QVERIFY(editAndSave(window, outside, QStringLiteral("changed\n")));
    QTest::qWait(kSettleMs);
    QThreadPool::globalInstance()->waitForDone();
    QCOMPARE(statusRuns(count), 1);
    QDir(sibling).removeRecursively();
}

// Save As from outside to a path under the root refreshes too.
void TestF2GitStatus::saveAsIntoRootRefreshes()
{
    Repo r;
    QVERIFY(r.init({"a.txt"}));
    regression::TempDir elsewhere;
    const QString outside = elsewhere.filePath(QStringLiteral("c.txt"));
    QVERIFY(write(outside, "c\n"));
    regression::TempDir bin;
    const QString count = bin.filePath(QStringLiteral("count"));
    ShimPath shim(bin, count, QStringLiteral("/nonexistent-slow-dir"));
    QVERIFY(shim.ok());
    MainWindow window;
    QVERIFY(rootedWindow(window, r.path, count));

    QString error;
    Editor *editor = window.openFileQuietly(outside, &error);
    QVERIFY2(editor, qPrintable(error));
    QCOMPARE(editor->document()->saveAs(r.at("moved.txt")), SaveResult::Ok);
    QTRY_COMPARE_WITH_TIMEOUT(statusRuns(count), 2, 5000);
}
