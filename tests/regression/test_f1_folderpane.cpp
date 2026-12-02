// F1 regression tests, T1 and T2 (spec 2026-12-02-folder-pane.md §5): a
// folder reaching the window by any route becomes the folder pane's root, and
// never reaches DocumentManager::openDocument (C1). The §3.1 dock and action
// cases are in test_f1_folderpane_ui.cpp.
#include "test_f1_folderpane.h"

#include "core/openoptions.h"
#include "core/singleinstance.h"

#include <QScopeGuard>
#include <QTemporaryDir>

#include <atomic>
#include <thread>

using namespace f1;


void TestF1FolderPane::cleanup()
{
    DocumentManager::instance().closeAllDocuments();
}

// C1: no route passes a folder to DocumentManager::openDocument. A failed
// open records lastOpenError, so an unchanged one proves it was not called.
void TestF1FolderPane::openFileQuietlyRefusesAFolder()
{
    regression::TempDir tmp;
    const QString dir = tmp.filePath(QStringLiteral("project"));
    QVERIFY(QDir().mkpath(dir));
    QVERIFY(!DocumentManager::instance().openDocument(tmp.filePath(QStringLiteral("missing.txt"))));
    const QString seeded = DocumentManager::instance().lastOpenError();

    MainWindow mw;
    const int documents = DocumentManager::instance().documents().size();  // with its Untitled
    QString error;
    QVERIFY(!mw.openFileQuietly(dir, &error));
    QVERIFY2(error.contains(QStringLiteral("is a folder")), qPrintable(error));
    QVERIFY2(error.contains(dir), qPrintable(error));
    QCOMPARE(DocumentManager::instance().lastOpenError(), seeded);
    QCOMPARE(DocumentManager::instance().documents().size(), documents);
}

// Editor::dropEvent receives most drops. A folder becomes the root, the file
// in the same drop opens as before, and no modal appears.
void TestF1FolderPane::folderDroppedOnTheEditorBecomesTheRoot()
{
    regression::TempDir tmp;
    const QString dir = tmp.filePath(QStringLiteral("dropped"));
    const QString file = tmp.filePath(QStringLiteral("note.txt"));
    QVERIFY(QDir().mkpath(dir));
    QVERIFY(makeFile(file));
    MainWindow mw;
    QVERIFY(showActive(mw));
    ModalGuard modals;

    QScopedPointer<QMimeData> mime(urlMime({dir, file}));
    dropOn(mw.currentEditor()->viewport(), mime.data());
    QTRY_COMPARE(mw.folderRoot(), dir);
    QTRY_COMPARE(tabPaths(mw), QStringList{file});
    QTest::qWait(100);
    QCOMPARE(modals.seen, QStringList());
    QVERIFY(folderDock(mw)->isVisible());
}

void TestF1FolderPane::folderDroppedOnTheWindowBecomesTheRoot()
{
    regression::TempDir tmp;
    const QString dir = tmp.filePath(QStringLiteral("dropped"));
    QVERIFY(QDir().mkpath(dir));
    MainWindow mw;
    QVERIFY(showActive(mw));
    ModalGuard modals;

    QScopedPointer<QMimeData> mime(urlMime({dir}));
    dropOn(&mw, mime.data());
    QTRY_COMPARE(mw.folderRoot(), dir);
    QTest::qWait(100);
    QCOMPARE(modals.seen, QStringList());
    QCOMPARE(tabPaths(mw), QStringList{QString()});  // the untouched Untitled tab only
}

// T2: `prime-edit a.txt dirA dirB`. The last folder is the root, the file
// opens, and no error tab or dialog stands for either folder.
void TestF1FolderPane::launchTakesTheLastFolderAndOpensTheFiles()
{
    regression::TempDir tmp;
    const QString file = tmp.filePath(QStringLiteral("a.txt"));
    const QString dirA = tmp.filePath(QStringLiteral("dirA"));
    const QString dirB = tmp.filePath(QStringLiteral("dirB"));
    QVERIFY(makeFile(file));
    QVERIFY(QDir().mkpath(dirA));
    QVERIFY(QDir().mkpath(dirB));
    MainWindow mw;
    QVERIFY(showActive(mw));
    ModalGuard modals;

    mw.openLaunchPaths({file, dirA, dirB}, OpenOptions());
    QCOMPARE(mw.folderRoot(), dirB);
    QCOMPARE(tabPaths(mw), QStringList{file});
    QTest::qWait(100);
    QCOMPARE(modals.seen, QStringList());
    QVERIFY(folderDock(mw)->isVisible());
    QVERIFY(actionNamed(mw, "folderPaneAction")->isChecked());
}

void TestF1FolderPane::trailingSlashIsCleaned()
{
    regression::TempDir tmp;
    const QString dir = tmp.filePath(QStringLiteral("dir"));
    QVERIFY(QDir().mkpath(dir));
    MainWindow mw;
    ModalGuard modals;

    mw.openLaunchPaths({dir + QStringLiteral("/")}, OpenOptions());
    QCOMPARE(mw.folderRoot(), dir);
    mw.setFolderRoot(dir + QStringLiteral("/./sub/../"), false);
    QCOMPARE(mw.folderRoot(), dir);
    QCOMPARE(modals.seen, QStringList());
}

// The same request forwarded by a second launch, through the real socket
// protocol (the in-process harness of test_npp_qw1), handled as main.cpp
// handles SingleInstance::openRequested.
void TestF1FolderPane::forwardedLaunchSplitsTheSameWay()
{
    // A short scratch XDG_RUNTIME_DIR (0700): the ctest one can exceed the
    // socket path limit, and the real one must never be reached.
    QTemporaryDir runtime(QStringLiteral("/tmp/pe-rt-XXXXXX"));
    QVERIFY(runtime.isValid());
    QVERIFY(QFile::setPermissions(runtime.path(),
                                  QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
    const QByteArray previousRuntime = qgetenv("XDG_RUNTIME_DIR");
    qputenv("XDG_RUNTIME_DIR", runtime.path().toUtf8());
    const auto restore = qScopeGuard([&] { qputenv("XDG_RUNTIME_DIR", previousRuntime); });
    QVERIFY(SingleInstance::serverName().startsWith(runtime.path() + "/"));

    regression::TempDir tmp;
    const QString file = tmp.filePath(QStringLiteral("a.txt"));
    const QString dirA = tmp.filePath(QStringLiteral("dirA"));
    const QString dirB = tmp.filePath(QStringLiteral("dirB"));
    QVERIFY(makeFile(file));
    QVERIFY(QDir().mkpath(dirA));
    QVERIFY(QDir().mkpath(dirB));
    MainWindow mw;
    ModalGuard modals;
    SingleInstance holder;
    QVERIFY(holder.acquire());
    QVERIFY(holder.listen());
    QObject::connect(&holder, &SingleInstance::openRequested, &mw,
                     [&mw](const QStringList &files, const OpenOptions &options) {
                         mw.openLaunchPaths(files, options);
                     }, Qt::QueuedConnection);

    std::atomic<bool> done{false};
    bool acked = false;
    std::thread client([&] {
        acked = SingleInstance::forward({file, dirA, dirB + QStringLiteral("/")}, OpenOptions());
        done = true;
    });
    QTRY_VERIFY_WITH_TIMEOUT(done.load(), 10000);
    client.join();
    QVERIFY(acked);
    QTRY_COMPARE_WITH_TIMEOUT(mw.folderRoot(), dirB, 3000);
    QTRY_COMPARE(tabPaths(mw), QStringList{file});
    QCOMPARE(modals.seen, QStringList());
}

PRIMEEDIT_REGRESSION_MAIN(TestF1FolderPane)
