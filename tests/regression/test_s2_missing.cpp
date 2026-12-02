// T5, core part (spec 2026-12-02-folder-pane-stage2, section 3.6, C6): a file
// that disappears outside PrimeEdit. DocumentManager rechecks after 250 ms,
// on a watcher event or through checkMissing (window focus, tab activation),
// and emits fileMissing only when the path is still gone. Document's missing
// flag feeds isModified() (and so drafts) only for normal documents. The UI
// half of T5 (the bar, Keep and Close, drafts) belongs to the S2 task.
#include "support.h"

#include "core/document.h"
#include "core/documentmanager.h"

#include <QElapsedTimer>
#include <QSignalSpy>

#include <cstdio>

namespace {

// Long enough for inotify events and a 250 ms recheck to be handled.
constexpr int kSettleMs = 900;

int countFor(const QSignalSpy &spy, const QString &path)
{
    int n = 0;
    for (const QList<QVariant> &args : spy)
        n += args.value(0).toString() == path ? 1 : 0;
    return n;
}

} // namespace

class TestS2Missing : public QObject
{
    Q_OBJECT

private slots:
    void cleanup();
    void deletedFileIsMissingAfterRecheck();
    void atomicReplaceIsAChangeNotMissing();
    void backWithinRecheckIsNotMissing();
    void checkMissingFindsRenamedParent();
    void checkMissingIgnoresBriefFailure();
    void checkMissingSkipsMissingAndPresent();
    void flagMakesNormalDocumentModified();
    void flagSparesPartialAndReadOnly();
    void saveClearsFlagAndRewatches();
};

void TestS2Missing::cleanup()
{
    DocumentManager::instance().closeAllDocuments();
    Document::setSizeThresholdsForTest(Document::MEDIUM_FILE_THRESHOLD, Document::LARGE_FILE_THRESHOLD);
}

void TestS2Missing::deletedFileIsMissingAfterRecheck()
{
    regression::TempDir tmp;
    const QString path = tmp.filePath(QStringLiteral("gone.txt"));
    QVERIFY(regression::writeBytes(path, "gone\n"));
    DocumentManager &manager = DocumentManager::instance();
    QVERIFY(manager.openDocument(path));
    QSignalSpy missing(&manager, &DocumentManager::fileMissing);
    QSignalSpy changed(&manager, &DocumentManager::fileExternallyModified);
    QElapsedTimer clock;
    clock.start();
    QVERIFY(QFile::remove(path));
    QTRY_COMPARE_WITH_TIMEOUT(countFor(missing, path), 1, 5000);
    QVERIFY2(clock.elapsed() >= DocumentManager::kMissingRecheckMs, "reported before the recheck");
    QTest::qWait(kSettleMs);
    QCOMPARE(countFor(missing, path), 1);
    QCOMPARE(countFor(changed, path), 0);  // never "changed by another program"
}

// A temporary file renamed over the path is a change, not a disappearance.
void TestS2Missing::atomicReplaceIsAChangeNotMissing()
{
    regression::TempDir tmp;
    const QString path = tmp.filePath(QStringLiteral("atomic.txt"));
    QVERIFY(regression::writeBytes(path, "v1\n"));
    DocumentManager &manager = DocumentManager::instance();
    QVERIFY(manager.openDocument(path));
    QSignalSpy missing(&manager, &DocumentManager::fileMissing);
    QSignalSpy changed(&manager, &DocumentManager::fileExternallyModified);
    const QString temp = tmp.filePath(QStringLiteral(".atomic.txt.tmp"));
    QVERIFY(regression::writeBytes(temp, "v2\n"));
    QVERIFY(::rename(QFile::encodeName(temp).constData(), QFile::encodeName(path).constData()) == 0);
    QTRY_VERIFY_WITH_TIMEOUT(countFor(changed, path) > 0, 5000);
    QTest::qWait(kSettleMs);
    QCOMPARE(countFor(missing, path), 0);
}

// Deleted, then put back before the 250 ms recheck: the watcher route goes on
// to the existing change flow, never to fileMissing.
void TestS2Missing::backWithinRecheckIsNotMissing()
{
    regression::TempDir tmp;
    const QString path = tmp.filePath(QStringLiteral("back.txt"));
    QVERIFY(regression::writeBytes(path, "one\n"));
    DocumentManager &manager = DocumentManager::instance();
    QVERIFY(manager.openDocument(path));
    QSignalSpy missing(&manager, &DocumentManager::fileMissing);
    QSignalSpy changed(&manager, &DocumentManager::fileExternallyModified);
    QVERIFY(QFile::remove(path));
    QTest::qWait(60);  // the watcher event is handled; the recheck is pending
    QVERIFY(regression::writeBytes(path, "two\n"));
    QTRY_VERIFY_WITH_TIMEOUT(countFor(changed, path) > 0, 5000);
    QTest::qWait(kSettleMs);
    QCOMPARE(countFor(missing, path), 0);
    QVERIFY(manager.watchedFiles().contains(path));
}

// R1-3: renaming the parent folder makes the watcher emit nothing; the focus
// and activation route (checkMissing) finds it.
void TestS2Missing::checkMissingFindsRenamedParent()
{
    regression::TempDir tmp;
    const QString dir = tmp.filePath(QStringLiteral("parent"));
    QVERIFY(QDir().mkpath(dir));
    const QString path = dir + QStringLiteral("/x.txt");
    QVERIFY(regression::writeBytes(path, "x\n"));
    DocumentManager &manager = DocumentManager::instance();
    Document *doc = manager.openDocument(path);
    QVERIFY(doc);
    QSignalSpy missing(&manager, &DocumentManager::fileMissing);
    QVERIFY(QDir().rename(dir, tmp.filePath(QStringLiteral("parent2"))));
    QTest::qWait(kSettleMs);
    QCOMPARE(countFor(missing, path), 0);  // the watcher saw nothing
    QElapsedTimer clock;
    clock.start();
    manager.checkMissing(doc);
    QCOMPARE(countFor(missing, path), 0);  // never at once
    QTRY_COMPARE_WITH_TIMEOUT(countFor(missing, path), 1, 5000);
    QVERIFY(clock.elapsed() >= DocumentManager::kMissingRecheckMs);
    manager.checkMissing(doc);  // a second activation while still pending or after
    QTest::qWait(kSettleMs);
    // Not marked missing yet (no Keep), so it is reported again; the window
    // shows one bar per path, as it does for the reload bar.
    QCOMPARE(countFor(missing, path), 2);
}

// R2-2: a focus check that finds the path back does nothing at all.
void TestS2Missing::checkMissingIgnoresBriefFailure()
{
    regression::TempDir tmp;
    const QString dir = tmp.filePath(QStringLiteral("parent"));
    QVERIFY(QDir().mkpath(dir));
    const QString path = dir + QStringLiteral("/x.txt");
    QVERIFY(regression::writeBytes(path, "x\n"));
    DocumentManager &manager = DocumentManager::instance();
    Document *doc = manager.openDocument(path);
    QVERIFY(doc);
    QSignalSpy missing(&manager, &DocumentManager::fileMissing);
    QSignalSpy changed(&manager, &DocumentManager::fileExternallyModified);
    const QString moved = tmp.filePath(QStringLiteral("moved"));
    QVERIFY(QDir().rename(dir, moved));
    manager.checkMissing(doc);
    QTest::qWait(50);
    QVERIFY(QDir().rename(moved, dir));
    QTest::qWait(kSettleMs);
    QCOMPARE(countFor(missing, path), 0);
    QCOMPARE(countFor(changed, path), 0);
}

void TestS2Missing::checkMissingSkipsMissingAndPresent()
{
    regression::TempDir tmp;
    const QString here = tmp.filePath(QStringLiteral("here.txt"));
    const QString gone = tmp.filePath(QStringLiteral("gone.txt"));
    QVERIFY(regression::writeBytes(here, "h\n"));
    QVERIFY(regression::writeBytes(gone, "g\n"));
    DocumentManager &manager = DocumentManager::instance();
    Document *present = manager.openDocument(here);
    Document *kept = manager.openDocument(gone);
    QVERIFY(present && kept);
    kept->markMissingOnDisk();  // already marked (by Keep or a trash)
    QSignalSpy missing(&manager, &DocumentManager::fileMissing);
    QVERIFY(QFile::remove(gone));
    manager.checkMissing(present);
    manager.checkMissing(kept);
    manager.checkMissing(manager.createDocument());  // untitled
    manager.checkMissing(nullptr);
    QTest::qWait(kSettleMs);
    QCOMPARE(missing.count(), 0);
}

// Spec 3.6 Keep for a normal document: modified (so a draft is written and
// closing asks), and the watch is removed (R1-5).
void TestS2Missing::flagMakesNormalDocumentModified()
{
    regression::TempDir tmp;
    const QString path = tmp.filePath(QStringLiteral("normal.txt"));
    QVERIFY(regression::writeBytes(path, "n\n"));
    DocumentManager &manager = DocumentManager::instance();
    Document *doc = manager.openDocument(path);
    QVERIFY(doc);
    QVERIFY(!doc->isModified());
    QVERIFY(manager.watchedFiles().contains(path));
    QSignalSpy modified(doc, &Document::modifiedChanged);
    QVERIFY(QFile::remove(path));
    doc->markMissingOnDisk();
    QVERIFY(doc->isMissingOnDisk());
    QVERIFY(doc->isModified());
    QCOMPARE(modified.count(), 1);
    QCOMPARE(modified.first().first().toBool(), true);
    QVERIFY(!manager.watchedFiles().contains(path));
    QVERIFY(!manager.closeDocument(doc));  // modified: the caller must ask
    doc->markMissingOnDisk();
    QCOMPARE(modified.count(), 1);
}

// R1-4, R2-2: the flag is set (it deduplicates the bar and drops the watch)
// but never makes a partial view or a read-only document modified or cached.
void TestS2Missing::flagSparesPartialAndReadOnly()
{
    regression::TempDir tmp;
    const QString partialPath = tmp.filePath(QStringLiteral("large.txt"));
    QVERIFY(regression::writeBytes(partialPath, QByteArray(4096, 'x') + "\n"));
    Document::setSizeThresholdsForTest(64, 1024);
    DocumentManager &manager = DocumentManager::instance();
    Document *partial = manager.openDocument(partialPath);
    QVERIFY(partial);
    QVERIFY(partial->isPartialView());
    const QString roPath = tmp.filePath(QStringLiteral("ro.txt"));
    QVERIFY(regression::writeBytes(roPath, "r\n"));
    Document::setSizeThresholdsForTest(Document::MEDIUM_FILE_THRESHOLD, Document::LARGE_FILE_THRESHOLD);
    Document *readOnly = manager.openDocument(roPath);
    QVERIFY(readOnly);
    readOnly->setReadOnly(true);

    for (Document *doc : {partial, readOnly}) {
        QSignalSpy modified(doc, &Document::modifiedChanged);
        doc->markMissingOnDisk();
        QVERIFY(doc->isMissingOnDisk());
        QVERIFY(!doc->isModified());
        QCOMPARE(modified.count(), 0);
        QVERIFY(!manager.watchedFiles().contains(doc->filePath()));
        QVERIFY(manager.closeDocument(doc));  // nothing to ask about
    }
}

// Spec 3.6: Save writes the file back, clears the flag and re-adds the watch,
// so a later external change is reported again (R1-5).
void TestS2Missing::saveClearsFlagAndRewatches()
{
    regression::TempDir tmp;
    const QString path = tmp.filePath(QStringLiteral("saved.txt"));
    QVERIFY(regression::writeBytes(path, "before\n"));
    DocumentManager &manager = DocumentManager::instance();
    Document *doc = manager.openDocument(path);
    QVERIFY(doc);
    QVERIFY(QFile::remove(path));
    doc->markMissingOnDisk();
    QVERIFY(!manager.watchedFiles().contains(path));

    QCOMPARE(doc->save(), SaveResult::Ok);
    QCOMPARE(regression::readBytes(path), QByteArray("before\n"));
    QVERIFY(!doc->isMissingOnDisk());
    QVERIFY(!doc->isModified());
    QVERIFY(manager.watchedFiles().contains(path));
    QTest::qWait(kSettleMs);  // the save's own echo passes silently

    QSignalSpy changed(&manager, &DocumentManager::fileExternallyModified);
    QVERIFY(regression::writeBytes(path, "external\n"));
    QTRY_VERIFY_WITH_TIMEOUT(countFor(changed, path) > 0, 5000);
}

PRIMEEDIT_REGRESSION_MAIN(TestS2Missing)

#include "test_s2_missing.moc"
