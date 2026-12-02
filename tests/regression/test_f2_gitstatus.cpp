// T6 (spec 2026-12-02-folder-pane.md, section 3.6): the folder pane's git
// markers. The reader cases call GitStatusReader::read directly on scratch
// repositories; the asynchronous cases drive a FileExplorer with a PATH shim
// in front of git that counts `status` runs and can make them slow (C5).
#include "support.h"

#include "core/gitstatusreader.h"
#include "ui/fileexplorer.h"
#include "ui/gitstatusdelegate.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFutureWatcherBase>
#include <QProcess>
#include <QStandardPaths>
#include <QThreadPool>

namespace {

int git(const QString &dir, const QStringList &args)
{
    QProcess proc;
    proc.setWorkingDirectory(dir);
    proc.setStandardInputFile(QProcess::nullDevice());
    proc.start(QStringLiteral("git"), QStringList{"-c", "user.name=t", "-c", "user.email=t@t",
                                                  "-c", "commit.gpgsign=false"} + args);
    if (!proc.waitForFinished(10000))
        return -1;
    return proc.exitStatus() == QProcess::NormalExit ? proc.exitCode() : -1;
}

bool write(const QString &path, const QByteArray &bytes)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    return regression::writeBytes(path, bytes);
}

// A repository whose listed files are committed.
struct Repo {
    regression::TempDir dir;
    QString path = dir.path();
    QString at(const QString &rel) const { return path + QLatin1Char('/') + rel; }

    bool init(const QStringList &files)
    {
        if (!dir.isValid() || git(path, {"init", "-q"}) != 0)
            return false;
        for (const QString &f : files)
            if (!write(at(f), "one\n"))
                return false;
        return git(path, {"add", "-A"}) == 0 && git(path, {"commit", "-q", "--no-verify", "-m", "i"}) == 0;
    }
};

GitStatus statusOf(const QHash<QString, GitStatus> &map, const QString &path)
{
    return map.value(path, GitStatus::Clean);
}

// Sets PATH for one scope and restores it once every pool thread is idle, so
// no running read sees the environment change under it.
class ShimPath
{
public:
    // `status` runs append a line to countFile; those run with a working
    // directory under slowDir sleep 3 s first.
    ShimPath(const regression::TempDir &bin, const QString &countFile, const QString &slowDir)
        : m_old(qgetenv("PATH"))
    {
        const QByteArray real = QFile::encodeName(QStandardPaths::findExecutable(QStringLiteral("git")));
        const QByteArray slow = QFile::encodeName(slowDir);
        const QByteArray script = "#!/bin/sh\ncase \" $* \" in *\" status \"*)\n"
            "  echo status >> '" + QFile::encodeName(countFile) + "'\n"
            "  case \"$(pwd -P)\" in '" + slow + "'|'" + slow + "'/*) sleep 3;; esac;;\nesac\n"
            "exec '" + real + "' \"$@\"\n";
        const QString shim = bin.filePath(QStringLiteral("git"));
        m_ok = regression::writeBytes(shim, script)
            && QFile::setPermissions(shim, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        qputenv("PATH", QFile::encodeName(bin.path()) + ':' + m_old);
    }
    ~ShimPath()
    {
        QThreadPool::globalInstance()->waitForDone();
        qputenv("PATH", m_old);
    }
    bool ok() const { return m_ok; }

private:
    QByteArray m_old;
    bool m_ok = false;
};

int statusRuns(const QString &countFile)
{
    return regression::readBytes(countFile).count('\n');
}

GitStatusDelegate *delegateOf(FileExplorer &explorer)
{
    return explorer.findChild<GitStatusDelegate *>();
}

QString canonical(const QString &path)
{
    return QFileInfo(path).canonicalFilePath();
}

} // namespace

class TestF2GitStatus : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void notARepositoryIsEmpty();
    void subfolderRootKeepsOnlyItsEntries();
    void nonAsciiNameIsMarked();
    void renamedThenModifiedSkipsTheSource();
    void ignoredFolderDoesNotMarkItsParent();
    void untrackedFolderMarksItself();
    void bothAddedIsConflicted();
    void symlinkRootKeepsTheDisplayedPath();
    void setRootPathDoesNotWaitForStatus();
    void staleResultForOldRootIsDropped();
    void resultAfterClearingRootIsDropped();
    void noRootStartsNoStatus();
};

void TestF2GitStatus::initTestCase()
{
    if (QStandardPaths::findExecutable(QStringLiteral("git")).isEmpty())
        QSKIP("git is not installed");
}

// The test TMPDIR lies inside the source checkout, so discovery is stopped at
// the scratch folder's parent to make it a folder outside every repository.
void TestF2GitStatus::notARepositoryIsEmpty()
{
    regression::TempDir dir;
    QVERIFY(write(dir.filePath("a.txt"), "x\n"));
    qputenv("GIT_CEILING_DIRECTORIES", QFile::encodeName(QFileInfo(dir.path()).absolutePath()));
    const QHash<QString, GitStatus> map = GitStatusReader::read(dir.path());
    qunsetenv("GIT_CEILING_DIRECTORIES");
    QVERIFY(map.isEmpty());
}

// Paths are joined to the root, not the top level; nothing outside the root
// appears, and the root itself is never marked.
void TestF2GitStatus::subfolderRootKeepsOnlyItsEntries()
{
    Repo r;
    QVERIFY(r.init({"sub/a.txt", "sub/deep/c.txt", "other/b.txt"}));
    QVERIFY(write(r.at("sub/a.txt"), "two\n") && write(r.at("sub/deep/c.txt"), "two\n")
            && write(r.at("other/b.txt"), "two\n"));
    const QString root = r.at("sub");
    const QHash<QString, GitStatus> map = GitStatusReader::read(root);
    QCOMPARE(int(statusOf(map, root + "/a.txt")), int(GitStatus::Modified));
    QCOMPARE(int(statusOf(map, root + "/deep/c.txt")), int(GitStatus::Modified));
    QCOMPARE(int(statusOf(map, root + "/deep")), int(GitStatus::Modified));
    for (auto it = map.cbegin(); it != map.cend(); ++it)
        QVERIFY2(it.key().startsWith(root + "/"), qPrintable("outside the root: " + it.key()));
}

void TestF2GitStatus::nonAsciiNameIsMarked()
{
    Repo r;
    const QString name = QStringLiteral("café.txt");
    QVERIFY(r.init({name}));
    QVERIFY(write(r.at(name), "two\n"));
    const QHash<QString, GitStatus> map = GitStatusReader::read(r.path);
    QCOMPARE(int(statusOf(map, r.at(name))), int(GitStatus::Modified));
}

// -z writes a rename as "XY new\0old\0"; the source must be skipped, not read
// as the next record, and the record after it must still parse. The source's
// name is shaped like a record ("?? ghost.txt"), so only skipping it keeps a
// phantom untracked "ghost.txt" out.
void TestF2GitStatus::renamedThenModifiedSkipsTheSource()
{
    Repo r;
    const QString source = QStringLiteral("?? ghost.txt");
    QVERIFY(r.init({source, "z.txt"}));
    QCOMPARE(git(r.path, {"mv", source, "new.txt"}), 0);
    QVERIFY(write(r.at("new.txt"), "two\n") && write(r.at("z.txt"), "two\n"));
    const QHash<QString, GitStatus> map = GitStatusReader::read(r.path);
    QCOMPARE(int(statusOf(map, r.at("new.txt"))), int(GitStatus::Modified));
    QVERIFY2(!map.contains(r.at("ghost.txt")) && !map.contains(r.at(source)),
             "the rename source was read as a record");
    QCOMPARE(int(statusOf(map, r.at("z.txt"))), int(GitStatus::Modified));
    QCOMPARE(map.size(), 2);
}

void TestF2GitStatus::ignoredFolderDoesNotMarkItsParent()
{
    Repo r;
    QVERIFY(write(r.at("pkg/.gitignore"), "build/\n"));
    QVERIFY(r.init({"pkg/src.c"}));
    QVERIFY(write(r.at("pkg/build/out.o"), "o\n"));
    const QHash<QString, GitStatus> map = GitStatusReader::read(r.path);
    QCOMPARE(int(statusOf(map, r.at("pkg/build"))), int(GitStatus::Ignored));
    QVERIFY2(!map.contains(r.at("pkg")), "an ignored entry marked its parent");
    QVERIFY2(!map.contains(r.at("pkg/build/")), "trailing '/' was kept");
}

void TestF2GitStatus::untrackedFolderMarksItself()
{
    Repo r;
    QVERIFY(r.init({"a.txt"}));
    QVERIFY(write(r.at("top/newdir/x.txt"), "x\n"));
    const QHash<QString, GitStatus> map = GitStatusReader::read(r.path);
    QCOMPARE(int(statusOf(map, r.at("top"))), int(GitStatus::Untracked));
    QCOMPARE(int(statusOf(map, r.at("a.txt"))), int(GitStatus::Clean));
}

// "AA" holds an 'A', so a parser that tests for Added first shows a merge
// conflict as a plain addition.
void TestF2GitStatus::bothAddedIsConflicted()
{
    Repo r;
    QVERIFY(r.init({"base.txt"}));
    QCOMPARE(git(r.path, {"checkout", "-q", "-b", "other"}), 0);
    QVERIFY(write(r.at("both.txt"), "theirs\n"));
    QCOMPARE(git(r.path, {"add", "both.txt"}), 0);
    QCOMPARE(git(r.path, {"commit", "-q", "--no-verify", "-m", "o"}), 0);
    QCOMPARE(git(r.path, {"checkout", "-q", "-"}), 0);
    QVERIFY(write(r.at("both.txt"), "ours\n"));
    QCOMPARE(git(r.path, {"add", "both.txt"}), 0);
    QCOMPARE(git(r.path, {"commit", "-q", "--no-verify", "-m", "m"}), 0);
    QVERIFY(git(r.path, {"merge", "-q", "other"}) != 0);
    const QHash<QString, GitStatus> map = GitStatusReader::read(r.path);
    QCOMPARE(int(statusOf(map, r.at("both.txt"))), int(GitStatus::Conflicted));
}

// git reports paths under the real top level; the tree shows them under the
// symlink the user opened, so that is the path the markers must use.
void TestF2GitStatus::symlinkRootKeepsTheDisplayedPath()
{
    Repo r;
    QVERIFY(r.init({"sub/a.txt"}));
    QVERIFY(write(r.at("sub/a.txt"), "two\n"));
    regression::TempDir links;
    const QString link = links.filePath(QStringLiteral("link"));
    QVERIFY(QFile::link(r.at("sub"), link));
    const QHash<QString, GitStatus> map = GitStatusReader::read(link);
    QCOMPARE(int(statusOf(map, link + "/a.txt")), int(GitStatus::Modified));
    QCOMPARE(map.size(), 1);
}

// C5: git runs on a pool thread, so setting the root returns at once even
// when status takes 3 s. The functional check (the read is still running and
// nothing is applied yet) runs everywhere; the 50 ms bound only where timing
// asserts are enabled.
void TestF2GitStatus::setRootPathDoesNotWaitForStatus()
{
    Repo r;
    QVERIFY(r.init({"a.txt"}));
    QVERIFY(write(r.at("u.txt"), "u\n"));
    regression::TempDir bin;
    const QString count = bin.filePath(QStringLiteral("count"));
    ShimPath shim(bin, count, canonical(r.path));
    QVERIFY(shim.ok());

    FileExplorer explorer;
    GitStatusDelegate *delegate = delegateOf(explorer);
    QVERIFY(delegate);
    QElapsedTimer timer;
    timer.start();
    explorer.setRootPath(r.path);
    const qint64 ms = timer.elapsed();
    qInfo("setRootPath with a 3 s git status took %lld ms", ms);
    QCOMPARE(int(delegate->fileStatus(r.at("u.txt"))), int(GitStatus::Clean));
    QFutureWatcherBase *watcher = explorer.findChild<QFutureWatcherBase *>();
    QVERIFY(watcher && watcher->isRunning());
#ifdef PRIMEEDIT_TIMING_ASSERTS
    QVERIFY2(ms < 50, qPrintable(QStringLiteral("%1 ms").arg(ms)));
#endif
    QTRY_COMPARE_WITH_TIMEOUT(int(delegate->fileStatus(r.at("u.txt"))), int(GitStatus::Untracked), 20000);
    QCOMPARE(statusRuns(count), 1);
}

// Root A's status is slow, B's is not: A's result arrives after B's and must
// not replace it.
void TestF2GitStatus::staleResultForOldRootIsDropped()
{
    Repo a;
    Repo b;
    QVERIFY(a.init({"a.txt"}) && b.init({"b.txt"}));
    QVERIFY(write(a.at("ua.txt"), "u\n") && write(b.at("ub.txt"), "u\n"));
    regression::TempDir bin;
    const QString count = bin.filePath(QStringLiteral("count"));
    ShimPath shim(bin, count, canonical(a.path));
    QVERIFY(shim.ok());

    FileExplorer explorer;
    GitStatusDelegate *delegate = delegateOf(explorer);
    explorer.setRootPath(a.path);
    explorer.setRootPath(b.path);
    QTRY_COMPARE_WITH_TIMEOUT(int(delegate->fileStatus(b.at("ub.txt"))), int(GitStatus::Untracked), 20000);
    QTRY_COMPARE_WITH_TIMEOUT(statusRuns(count), 2, 20000);
    QThreadPool::globalInstance()->waitForDone();
    QTest::qWait(200);  // deliver any queued finish from A's read
    QCOMPARE(int(delegate->fileStatus(a.at("ua.txt"))), int(GitStatus::Clean));
    QCOMPARE(int(delegate->fileStatus(b.at("ub.txt"))), int(GitStatus::Untracked));
}

// Close Folder while a read runs: no new read replaces the pending one, so
// only the generation check keeps the old root's markers from coming back.
void TestF2GitStatus::resultAfterClearingRootIsDropped()
{
    Repo a;
    QVERIFY(a.init({"a.txt"}) && write(a.at("ua.txt"), "u\n"));
    regression::TempDir bin;
    const QString count = bin.filePath(QStringLiteral("count"));
    ShimPath shim(bin, count, canonical(a.path));
    QVERIFY(shim.ok());

    FileExplorer explorer;
    GitStatusDelegate *delegate = delegateOf(explorer);
    explorer.setRootPath(a.path);
    explorer.setRootPath(QString());
    QTRY_COMPARE_WITH_TIMEOUT(statusRuns(count), 1, 20000);
    QThreadPool::globalInstance()->waitForDone();
    QTest::qWait(200);  // deliver the queued finish from A's read
    QCOMPARE(int(delegate->fileStatus(a.at("ua.txt"))), int(GitStatus::Clean));
}

// C5: a FileExplorer with no root runs no `status`, at construction or on
// Refresh. The test HOME sits inside the source checkout, a git worktree, so
// a default root of the home folder would run one.
void TestF2GitStatus::noRootStartsNoStatus()
{
    regression::TempDir bin;
    const QString count = bin.filePath(QStringLiteral("count"));
    ShimPath shim(bin, count, QStringLiteral("/nonexistent-slow-dir"));
    QVERIFY(shim.ok());
    {
        FileExplorer explorer;
        QVERIFY(explorer.rootPath().isEmpty());
        QVERIFY(QMetaObject::invokeMethod(&explorer, "onRefresh"));
        QThreadPool::globalInstance()->waitForDone();
        QTest::qWait(100);
    }
    QCOMPARE(statusRuns(count), 0);
}

PRIMEEDIT_REGRESSION_MAIN(TestF2GitStatus)
#include "test_f2_gitstatus.moc"
