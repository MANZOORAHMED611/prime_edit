// A1 bug 1, output-gate round 1: vectors the first fix missed, each found by
// driving the shipped code on git 2.34.
//  - `git status` rewrites the index after a refresh and runs the
//    post-index-change hook (core.hooksPath or .git/hooks).
//  - `git cat-file` in a partial clone lazily fetches a missing blob through
//    the repository's remote: an ext:: URL or remote.<name>.uploadpack.
//  - git 2.34 treats core.fsmonitor as a hook path, so `core.fsmonitor=false`
//    ran a program called `false` found through PATH (cwd = the repository).
// Plus two correctness checks on the same code: a `text eol=crlf` file must
// not show false gutter marks, and a filter from the user's own global config
// (git-lfs style) must keep working in the explorer's status.
//
// Each security test proves its fixture is armed with plain git first.
#include "test_a1_git.h"

#include "core/gitgutter.h"
#include "core/gitstatusreader.h"

#include <QDir>
#include <QStandardPaths>

namespace {

// Sets an environment variable for one scope and restores it afterwards.
class EnvGuard
{
public:
    EnvGuard(const char *name, const QByteArray &value)
        : m_name(name), m_had(qEnvironmentVariableIsSet(name)), m_old(qgetenv(name))
    {
        qputenv(name, value);
    }
    ~EnvGuard()
    {
        if (m_had)
            qputenv(m_name, m_old);
        else
            qunsetenv(m_name);
    }

private:
    const char *m_name;
    bool m_had;
    QByteArray m_old;
};

QByteArray gitOutput(const QString &dir, const QStringList &args)
{
    QProcess proc;
    proc.setWorkingDirectory(dir);
    proc.start(QStringLiteral("git"), args);
    proc.waitForFinished(10000);
    return proc.readAllStandardOutput().trimmed();
}

// Status from the folder pane's reader, plus proof that status really ran: an
// untracked file must come back as Untracked.
GitStatus explorerStatus(EvilRepo &r, bool *statusRan)
{
    const QString untracked = r.repoDir.filePath(QStringLiteral("u.dat"));
    regression::writeBytes(untracked, "u\n");
    const QHash<QString, GitStatus> statuses = GitStatusReader::read(r.repo);
    *statusRan = statuses.value(untracked, GitStatus::Clean) == GitStatus::Untracked;
    return statuses.value(r.file, GitStatus::Clean);
}

// Hook post-index-change, either through core.hooksPath to a directory in the
// worktree or in .git/hooks (an unpacked archive can ship either).
bool armIndexHook(EvilRepo &r, const QByteArray &where)
{
    const QByteArray body = "echo post-index-change >> '" + QFile::encodeName(r.marker) + "'\n";
    if (where == "hooksPath") {
        return QDir(r.repo).mkdir(QStringLiteral("hooks"))
            && writeScript(r.repoDir.filePath("hooks/post-index-change"), body)
            && r.config(QStringLiteral("core.hooksPath"), QStringLiteral("hooks"));
    }
    return writeScript(r.repoDir.filePath(".git/hooks/post-index-change"), body);
}

// Turns the repository into a partial clone whose HEAD blob of a.txt is
// missing, so reading it makes git fetch from "origin".
bool makePartialClone(EvilRepo &r, const QByteArray &transport)
{
    const QByteArray blob = gitOutput(r.repo, {"rev-parse", "HEAD:a.txt"});
    const QString object = r.repoDir.filePath(".git/objects/" + blob.left(2) + "/" + blob.mid(2));
    const QString hook = r.outside.filePath(QStringLiteral("hook"));
    bool ok = blob.size() == 40 && QFile::remove(object)
        && r.config("core.repositoryformatversion", "1") && r.config("extensions.partialClone", "origin")
        && r.config("remote.origin.promisor", "true");
    if (transport == "ext")
        return ok && r.config("remote.origin.url", "ext::" + hook) && r.config("protocol.ext.allow", "always");
    const QString remote = r.outside.filePath(QStringLiteral("remote.git"));
    return ok && runGit(r.outside.path(), {"init", "-q", "--bare", remote}) == 0
        && r.config("remote.origin.url", remote) && r.config("remote.origin.uploadpack", hook);
}

} // namespace

class TestA1GitVectors : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void indexHookDoesNotRun_data();
    void indexHookDoesNotRun();
    void partialCloneFetchDoesNotRun_data();
    void partialCloneFetchDoesNotRun();
    void fsmonitorFalseIsNotAProgram();
    void crlfFileShowsNoFalseMarks();
    void userGlobalFilterStillApplies();
};

void TestA1GitVectors::initTestCase()
{
    if (QStandardPaths::findExecutable(QStringLiteral("git")).isEmpty())
        QSKIP("git is not installed");
}

void TestA1GitVectors::indexHookDoesNotRun_data()
{
    QTest::addColumn<QByteArray>("where");
    QTest::newRow("core.hooksPath") << QByteArray("hooksPath");
    QTest::newRow(".git/hooks") << QByteArray("dotgit");
}

void TestA1GitVectors::indexHookDoesNotRun()
{
    QFETCH(QByteArray, where);
    EvilRepo armed;
    QVERIFY(armed.setUpPlain() && armIndexHook(armed, where) && touchMtime(armed.file));
    runGit(armed.repo, {"status", "--porcelain"});
    QVERIFY2(armed.markerText().contains("post-index-change"), "plain git status did not run the hook");

    EvilRepo r;
    QVERIFY(r.setUpPlain() && armIndexHook(r, where) && touchMtime(r.file));
    bool statusRan = false;
    const GitStatus status = explorerStatus(r, &statusRan);
    QVERIFY2(!r.markerExists(), qPrintable("repository program ran: " + r.markerText()));
    QVERIFY(statusRan);
    QCOMPARE(int(status), int(GitStatus::Clean));
}

void TestA1GitVectors::partialCloneFetchDoesNotRun_data()
{
    QTest::addColumn<QByteArray>("transport");
    QTest::newRow("ext-url") << QByteArray("ext");
    QTest::newRow("uploadpack") << QByteArray("uploadpack");
}

// The blob is unknown, so the gutter shows nothing rather than "all Added".
void TestA1GitVectors::partialCloneFetchDoesNotRun()
{
    QFETCH(QByteArray, transport);
    EvilRepo armed;
    QVERIFY(armed.setUpPlain() && makePartialClone(armed, transport));
    runGit(armed.repo, {"cat-file", "blob", "HEAD:a.txt"});
    QVERIFY2(armed.markerExists(), "plain git cat-file did not fetch through the remote");

    EvilRepo r;
    QVERIFY(r.setUpPlain() && makePartialClone(r, transport));
    GitGutter gutter;
    gutter.updateForFile(r.file, QString::fromUtf8(kEditedText));
    QVERIFY2(!r.markerExists(), qPrintable("repository program ran: " + r.markerText()));
    QCOMPARE(describe(gutter.changes()), QString());
}

// A relative PATH entry first, and an executable named `false` in the
// repository: on git 2.34 `-c core.fsmonitor=false` would run it.
void TestA1GitVectors::fsmonitorFalseIsNotAProgram()
{
    EvilRepo r;
    QVERIFY(r.setUpPlain());
    QVERIFY(writeScript(r.repoDir.filePath("false"),
                        "echo path-false >> '" + QFile::encodeName(r.marker) + "'\nexit 1\n"));
    EnvGuard path("PATH", ".:" + qgetenv("PATH"));
    bool statusRan = false;
    explorerStatus(r, &statusRan);
    QVERIFY2(!r.markerExists(), qPrintable("repository program ran: " + r.markerText()));
    QVERIFY(statusRan);
}

// The blob holds LF, the working tree CRLF; the editor sees CRLF. Only a real
// edit may be marked.
void TestA1GitVectors::crlfFileShowsNoFalseMarks()
{
    EvilRepo r;
    QVERIFY(r.outside.isValid() && r.repoDir.isValid());
    const QByteArray crlf = "l1\r\nl2\r\nl3\r\n";
    QVERIFY(runGit(r.repo, {"init", "-q"}) == 0);
    QVERIFY(regression::writeBytes(r.repoDir.filePath(".gitattributes"), "a.txt text eol=crlf\n"));
    QVERIFY(regression::writeBytes(r.file, crlf));
    QVERIFY(runGit(r.repo, {"add", "."}) == 0);
    QVERIFY(runGit(r.repo, {"-c", "user.name=t", "-c", "user.email=t@t", "commit", "-q", "--no-verify", "-m", "i"}) == 0);
    GitGutter gutter;
    gutter.updateForFile(r.file, QString());
    QCOMPARE(describe(gutter.changes()), QString());
    gutter.updateForFile(r.file, QString::fromLatin1(crlf));
    QCOMPARE(describe(gutter.changes()), QString());
    gutter.updateForFile(r.file, QStringLiteral("l1\r\nL2\r\nl3\r\n"));
    QCOMPARE(describe(gutter.changes()), QStringLiteral("%1@2+1").arg(int(GitLineChange::Modified)));
}

// The user's own global filter (here: store upper case) is trusted and must
// still apply, or every such file shows as Modified.
void TestA1GitVectors::userGlobalFilterStillApplies()
{
    EvilRepo r;
    QVERIFY(r.outside.isValid() && r.repoDir.isValid());
    const QString global = r.outside.filePath(QStringLiteral("global.gitconfig"));
    QVERIFY(regression::writeBytes(global, "[filter \"up\"]\n\tclean = tr a-z A-Z\n"));
    EnvGuard env("GIT_CONFIG_GLOBAL", QFile::encodeName(global));
    QVERIFY(runGit(r.repo, {"init", "-q"}) == 0);
    QVERIFY(regression::writeBytes(r.repoDir.filePath(".gitattributes"), "a.txt filter=up\n"));
    QVERIFY(regression::writeBytes(r.file, kHeadText));
    QVERIFY(runGit(r.repo, {"add", "."}) == 0);
    QVERIFY(runGit(r.repo, {"-c", "user.name=t", "-c", "user.email=t@t", "commit", "-q", "--no-verify", "-m", "i"}) == 0);
    QVERIFY(touchMtime(r.file));
    bool statusRan = false;
    const GitStatus status = explorerStatus(r, &statusRan);
    QVERIFY(statusRan);
    QCOMPARE(int(status), int(GitStatus::Clean));
}

PRIMEEDIT_REGRESSION_MAIN(TestA1GitVectors)
#include "test_a1_git_vectors.moc"
