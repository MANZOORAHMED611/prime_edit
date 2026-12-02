// T5, the UI half (spec 2026-12-02-folder-pane-stage2, §3.6; C5, C6): a file
// that disappears outside PrimeEdit gets the "no longer exists on disk" bar
// with Keep and Close, never a Reload. The core half (the 250 ms recheck,
// checkMissing, the flag) is test_s2_missing.
#include "test_s2_ui.h"

#include <QGuiApplication>

using namespace s2ui;

namespace {

constexpr int kSettleMs = 900;  // inotify plus the 250 ms recheck

bool invokeSlot(MainWindow &mw, const char *slot)
{
    return QMetaObject::invokeMethod(&mw, slot, Qt::DirectConnection);
}

QString cacheDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/sessions/unsaved");
}

int draftCount()
{
    return QDir(cacheDir()).entryList({QStringLiteral("*.json")}, QDir::Files).size();
}

QString missingText(const QString &name)
{
    return QStringLiteral("'%1' no longer exists on disk.").arg(name);
}

// The window regains focus: what applicationStateChanged(Active) delivers.
void refocus()
{
    emit qApp->applicationStateChanged(Qt::ApplicationActive);
}

bool renamePath(const QString &from, const QString &to)
{
    return ::rename(QFile::encodeName(from).constData(), QFile::encodeName(to).constData()) == 0;
}

} // namespace

class TestS2MissingUi : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanup();
    void deletedCleanFileKeep();
    void deletedCleanFileClose();
    void renamedParentFoundOnFocus();
    void renamedParentFoundOnTabActivation();
    void backgroundTabGetsTheBarWhenActivated();
    void atomicReplaceShowsTheReloadBar();
    void deletedAndBackShowsNoBar();
    void saveOnAKeptDocument();
    void briefStatFailureOnFocusShowsNoBar();
    void partialViewKeepIsNotCachedAndNotAskedAgain();
    void readOnlyKeepIsNotCached();
};

void TestS2MissingUi::initTestCase()
{
    prepareScratchData();
}

void TestS2MissingUi::cleanup()
{
    DocumentManager::instance().clearRecentFiles();
    Document::setSizeThresholdsForTest(Document::MEDIUM_FILE_THRESHOLD, Document::LARGE_FILE_THRESHOLD);
    QDir(cacheDir()).removeRecursively();
}

// Keep: modified, a draft, no watch, nothing in Open Recent, Close asks.
void TestS2MissingUi::deletedCleanFileKeep()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("k.txt"), "kept text\n"));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    // A preview open: not in Open Recent, and Keep's pin must not add it.
    const QModelIndex index = waitIndex(mw, tmp.filePath("k.txt"));
    QTest::mouseClick(treeOf(mw)->viewport(), Qt::LeftButton, {}, treeOf(mw)->visualRect(index).center());
    Editor *editor = nullptr;
    QTRY_VERIFY_WITH_TIMEOUT((editor = editorFor(mw, tmp.filePath("k.txt"))) != nullptr, 5000);
    QVERIFY(editor->isPreviewTab());
    mw.setSessionAutosaveEnabled(true);
    QVERIFY(QFile::remove(tmp.filePath("k.txt")));
    QTRY_COMPARE_WITH_TIMEOUT(barText(mw), missingText("k.txt"), 5000);
    QVERIFY(!barButton(mw, QStringLiteral("Reload")));
    QPushButton *keep = barButton(mw, QStringLiteral("Keep"));
    QVERIFY(keep && barButton(mw, QStringLiteral("Close")));
    keep->click();
    QVERIFY(editor->document()->isMissingOnDisk());
    QVERIFY(editor->document()->isModified());
    QVERIFY(!editor->isPreviewTab());
    QCOMPARE(tabTextOf(editor), QStringLiteral("k.txt *"));
    QVERIFY(!DocumentManager::instance().watchedFiles().contains(tmp.filePath("k.txt")));
    QVERIFY(DocumentManager::instance().recentFiles().isEmpty());
    QCOMPARE(draftCount(), 1);
    mw.setSessionAutosaveEnabled(false);

    UiScript script;
    BoxSeen asked;
    script.add(answerBox(QStringLiteral("Cancel"), &asked));
    QVERIFY(invokeSlot(mw, "closeFile"));
    QTRY_VERIFY_WITH_TIMEOUT(script.done(), 5000);
    QVERIFY(asked.text.contains(QStringLiteral("k.txt")));
    QCOMPARE(editorFor(mw, tmp.filePath("k.txt")), editor);
}

void TestS2MissingUi::deletedCleanFileClose()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("c.txt")));
    QVERIFY(makeFile(tmp.filePath("other.txt")));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    QVERIFY(mw.openFile(tmp.filePath("other.txt")));
    QVERIFY(mw.openFile(tmp.filePath("c.txt")));
    QVERIFY(QFile::remove(tmp.filePath("c.txt")));
    QTRY_COMPARE_WITH_TIMEOUT(barText(mw), missingText("c.txt"), 5000);
    UiScript script;
    barButton(mw, QStringLiteral("Close"))->click();
    QTRY_VERIFY(!editorFor(mw, tmp.filePath("c.txt")));
    QVERIFY(editorFor(mw, tmp.filePath("other.txt")));
    QVERIFY2(script.unexpected.isEmpty(), qPrintable(script.unexpected.join('\n')));
}

// R1-3: the watcher says nothing when a parent folder is renamed.
void TestS2MissingUi::renamedParentFoundOnFocus()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("dir/x.txt")));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    QVERIFY(mw.openFile(tmp.filePath("dir/x.txt")));
    QVERIFY(renamePath(tmp.filePath("dir"), tmp.filePath("dir2")));
    QTest::qWait(kSettleMs);
    QVERIFY(barText(mw).isEmpty());
    refocus();
    QTRY_COMPARE_WITH_TIMEOUT(barText(mw), missingText("x.txt"), 3000);
}

void TestS2MissingUi::renamedParentFoundOnTabActivation()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("dir/x.txt")));
    QVERIFY(makeFile(tmp.filePath("y.txt")));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    Editor *x = mw.openFile(tmp.filePath("dir/x.txt"));
    QVERIFY(mw.openFile(tmp.filePath("y.txt")));
    QVERIFY(renamePath(tmp.filePath("dir"), tmp.filePath("dir2")));
    QTest::qWait(kSettleMs);
    QVERIFY(barText(mw).isEmpty());
    mw.tabWidget()->setCurrentWidget(x);
    QTRY_COMPARE_WITH_TIMEOUT(barText(mw), missingText("x.txt"), 3000);
}

void TestS2MissingUi::backgroundTabGetsTheBarWhenActivated()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("bg.txt")));
    QVERIFY(makeFile(tmp.filePath("fg.txt")));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    Editor *bg = mw.openFile(tmp.filePath("bg.txt"));
    QVERIFY(mw.openFile(tmp.filePath("fg.txt")));
    QVERIFY(QFile::remove(tmp.filePath("bg.txt")));
    QTest::qWait(kSettleMs);
    QVERIFY(barText(mw).isEmpty());
    mw.tabWidget()->setCurrentWidget(bg);
    QTRY_COMPARE_WITH_TIMEOUT(barText(mw), missingText("bg.txt"), 3000);
}

void TestS2MissingUi::atomicReplaceShowsTheReloadBar()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("a.txt"), "v1\n"));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    QVERIFY(mw.openFile(tmp.filePath("a.txt")));
    QVERIFY(makeFile(tmp.filePath(".a.txt.tmp"), "v2\n"));
    QVERIFY(renamePath(tmp.filePath(".a.txt.tmp"), tmp.filePath("a.txt")));
    QTRY_VERIFY_WITH_TIMEOUT(barText(mw).contains(QStringLiteral("changed by another program")), 5000);
    QTest::qWait(kSettleMs);
    QVERIFY(barText(mw).contains(QStringLiteral("changed by another program")));
}

void TestS2MissingUi::deletedAndBackShowsNoBar()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("b.txt"), "same\n"));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    Editor *editor = mw.openFile(tmp.filePath("b.txt"));
    QVERIFY(editor);
    QVERIFY(QFile::remove(tmp.filePath("b.txt")));
    QTest::qWait(60);
    QVERIFY(makeFile(tmp.filePath("b.txt"), "same\n"));
    QTest::qWait(kSettleMs);
    QVERIFY(!barText(mw).contains(QStringLiteral("no longer exists")));
    QVERIFY(!editor->document()->isMissingOnDisk());
}

// Save writes the file back, watches it again and clears the flag.
void TestS2MissingUi::saveOnAKeptDocument()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("s.txt"), "body\n"));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    Editor *editor = mw.openFile(tmp.filePath("s.txt"));
    QVERIFY(editor);
    QVERIFY(QFile::remove(tmp.filePath("s.txt")));
    QTRY_COMPARE_WITH_TIMEOUT(barText(mw), missingText("s.txt"), 5000);
    barButton(mw, QStringLiteral("Keep"))->click();
    QVERIFY(editor->document()->isModified());
    QVERIFY(invokeSlot(mw, "saveFile"));
    QCOMPARE(regression::readBytes(tmp.filePath("s.txt")), QByteArray("body\n"));
    QVERIFY(!editor->document()->isMissingOnDisk());
    QVERIFY(!editor->document()->isModified());
    QVERIFY(DocumentManager::instance().watchedFiles().contains(tmp.filePath("s.txt")));
    QCOMPARE(tabTextOf(editor), QStringLiteral("s.txt"));
}

// R2-2: a focus check that finds the path back within 250 ms does nothing.
void TestS2MissingUi::briefStatFailureOnFocusShowsNoBar()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("dir/f.txt"), "f\n"));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    QVERIFY(mw.openFile(tmp.filePath("dir/f.txt")));
    QVERIFY(renamePath(tmp.filePath("dir"), tmp.filePath("dir.moving")));  // no watcher event
    refocus();
    QTest::qWait(50);
    QVERIFY(renamePath(tmp.filePath("dir.moving"), tmp.filePath("dir")));
    QTest::qWait(kSettleMs);
    QVERIFY2(barText(mw).isEmpty(), qPrintable(barText(mw)));
}

// R1-4, R2-2: a partial (large-file) view is flagged but never modified or
// cached; refocusing does not bring its bar back; there is no Save As advice.
void TestS2MissingUi::partialViewKeepIsNotCachedAndNotAskedAgain()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("big.log"), QByteArray(4096, 'x') + '\n'));
    Document::setSizeThresholdsForTest(512, 1024);
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    Editor *editor = mw.openFile(tmp.filePath("big.log"));
    QVERIFY(editor && editor->document()->isPartialView());
    mw.setSessionAutosaveEnabled(true);
    QVERIFY(QFile::remove(tmp.filePath("big.log")));
    QTRY_COMPARE_WITH_TIMEOUT(barText(mw), QStringLiteral("'big.log' no longer exists on disk. "
                                                          "This view cannot be saved back."), 5000);
    barButton(mw, QStringLiteral("Keep"))->click();
    QVERIFY(editor->document()->isMissingOnDisk());
    QVERIFY(!editor->document()->isModified());
    QCOMPARE(draftCount(), 0);
    mw.setSessionAutosaveEnabled(false);
    refocus();
    QTest::qWait(kSettleMs);
    QVERIFY2(barText(mw).isEmpty(), qPrintable(barText(mw)));
}

void TestS2MissingUi::readOnlyKeepIsNotCached()
{
    regression::TempDir tmp;
    QVERIFY(makeFile(tmp.filePath("ro.txt"), "ro\n"));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    Editor *editor = mw.openFile(tmp.filePath("ro.txt"));
    QVERIFY(editor);
    editor->document()->setReadOnly(true);
    mw.setSessionAutosaveEnabled(true);
    QVERIFY(QFile::remove(tmp.filePath("ro.txt")));
    QTRY_COMPARE_WITH_TIMEOUT(barText(mw), QStringLiteral("'ro.txt' no longer exists on disk. This view cannot "
                                                          "be saved back; use Save As to keep a copy."), 5000);
    barButton(mw, QStringLiteral("Keep"))->click();
    QVERIFY(editor->document()->isMissingOnDisk());
    QVERIFY(!editor->document()->isModified());
    QCOMPARE(draftCount(), 0);
    mw.setSessionAutosaveEnabled(false);
}

PRIMEEDIT_REGRESSION_MAIN(TestS2MissingUi)

#include "test_s2_missing_ui.moc"
