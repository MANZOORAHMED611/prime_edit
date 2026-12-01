// A1 bug 1: a repository's own git config ran programs when the user edited a
// file in it. The git gutter refreshes 1 s after every edit, and the file
// explorer reads `git status` whenever it shows a folder; both ran git with the
// repository's config in force, so `[diff] external`, `[core] fsmonitor`,
// textconv and clean-filter drivers executed whatever the repository named.
//
// Every test arms a repository with all of those vectors pointing at scripts
// that append to a marker file outside the repository, proves the fixture is
// armed by running plain `git diff` / `git status` once (the marker must
// appear), then drives the app code and requires the marker to stay absent
// while the gutter / status results stay correct.
#include "support.h"

#include "core/gitgutter.h"
#include "ui/gitstatusdelegate.h"

#include <QFile>
#include <QProcess>
#include <QStandardPaths>

namespace {

const QByteArray kHeadText = "l1\nl2\nl3\nl4\nl5\n";
// Line 2 modified, line 6 added.
const QByteArray kEditedText = "l1\nL2\nl3\nl4\nl5\nl6\n";
// Same size as kHeadText, so git must hash the file (running clean filters)
// to see that it changed.
const QByteArray kSameSizeText = "l1\nL2\nl3\nl4\nl5\n";

// Runs git with the given arguments in dir; returns its exit code (-1 if it
// did not finish). Output is discarded: only side effects matter here.
int runGit(const QString &dir, const QStringList &args)
{
    QProcess proc;
    proc.setWorkingDirectory(dir);
    proc.setStandardInputFile(QProcess::nullDevice());
    proc.start(QStringLiteral("git"), args);
    if (!proc.waitForFinished(10000))
        return -1;
    return proc.exitStatus() == QProcess::NormalExit ? proc.exitCode() : -1;
}

bool writeScript(const QString &path, const QByteArray &body)
{
    if (!regression::writeBytes(path, "#!/bin/sh\n" + body))
        return false;
    return QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
}

// A committed repository whose config and attributes name hostile programs.
struct EvilRepo {
    regression::TempDir outside;  // holds the scripts and the marker
    regression::TempDir repoDir;
    QString repo = repoDir.path();
    QString marker = outside.filePath(QStringLiteral("ran.log"));
    QString file = repoDir.filePath(QStringLiteral("a.txt"));

    bool scripts()
    {
        const QByteArray m = QFile::encodeName(marker);
        return writeScript(outside.filePath("hook"), "echo \"hook $*\" >> '" + m + "'\n")
            && writeScript(outside.filePath("textconv"), "echo textconv >> '" + m + "'\ncat \"$1\"\n")
            && writeScript(outside.filePath("filter"), "echo filter >> '" + m + "'\ncat\n");
    }

    bool commit()
    {
        return runGit(repo, {"init", "-q"}) == 0
            && regression::writeBytes(file, kHeadText)
            && runGit(repo, {"add", "a.txt"}) == 0
            && runGit(repo, {"-c", "user.name=t", "-c", "user.email=t@t", "-c", "commit.gpgsign=false",
                             "commit", "-q", "--no-verify", "-m", "init"}) == 0;
    }

    bool arm()
    {
        const QString hook = outside.filePath("hook");
        const QList<QStringList> settings = {
            {"core.fsmonitor", hook},
            {"diff.external", hook},
            {"diff.evil.command", hook},
            {"diff.evil.textconv", outside.filePath("textconv")},
            {"filter.evil.clean", outside.filePath("filter")},
            {"filter.evil.smudge", outside.filePath("filter")},
        };
        for (const QStringList &kv : settings)
            if (runGit(repo, {"config", kv[0], kv[1]}) != 0)
                return false;
        return regression::writeBytes(repoDir.filePath(".gitattributes"), "* diff=evil filter=evil\n");
    }

    bool setUp() { return outside.isValid() && repoDir.isValid() && scripts() && commit() && arm(); }
    bool markerExists() const { return QFile::exists(marker); }
    QString markerText() const { return QString::fromLocal8Bit(regression::readBytes(marker)); }
};

QString describe(const QVector<GitLineChange> &changes)
{
    QStringList parts;
    for (const GitLineChange &c : changes)
        parts << QStringLiteral("%1@%2+%3").arg(int(c.type)).arg(c.startLine).arg(c.lineCount);
    return parts.join(QLatin1Char(' '));
}

const QString kExpectedChanges = QStringLiteral("%1@2+1 %2@6+1")
                                     .arg(int(GitLineChange::Modified))
                                     .arg(int(GitLineChange::Added));

} // namespace

class TestA1GitGutter : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void fixtureIsArmed();
    void statusFixtureIsArmed();
    void unsavedEditRunsNoRepoProgram();
    void savedFileRunsNoRepoProgram();
    void statusRunsNoRepoProgram();
};

void TestA1GitGutter::initTestCase()
{
    if (QStandardPaths::findExecutable(QStringLiteral("git")).isEmpty())
        QSKIP("git is not installed");
}

// Without this the other tests could pass vacuously.
void TestA1GitGutter::fixtureIsArmed()
{
    EvilRepo r;
    QVERIFY(r.setUp());
    QVERIFY(regression::writeBytes(r.file, kEditedText));
    runGit(r.repo, {"diff", "HEAD", "--", "a.txt"});
    QVERIFY2(r.markerExists(), "plain git diff did not run the repository's programs");
}

void TestA1GitGutter::statusFixtureIsArmed()
{
    EvilRepo r;
    QVERIFY(r.setUp());
    QVERIFY(regression::writeBytes(r.file, kSameSizeText));
    runGit(r.repo, {"status", "--porcelain"});
    QVERIFY2(r.markerText().contains(QStringLiteral("hook")), "plain git status did not run fsmonitor");
    QVERIFY2(r.markerText().contains(QStringLiteral("filter")), "plain git status did not run the clean filter");
}

void TestA1GitGutter::unsavedEditRunsNoRepoProgram()
{
    EvilRepo r;
    QVERIFY(r.setUp());
    GitGutter gutter;
    gutter.updateForFile(r.file, QString::fromUtf8(kEditedText));
    QVERIFY2(!r.markerExists(), qPrintable("repository program ran: " + r.markerText()));
    QCOMPARE(describe(gutter.changes()), kExpectedChanges);
}

// Empty content means "diff the saved file", the path that used to run
// `git diff HEAD` in the working tree.
void TestA1GitGutter::savedFileRunsNoRepoProgram()
{
    EvilRepo r;
    QVERIFY(r.setUp());
    QVERIFY(regression::writeBytes(r.file, kEditedText));
    GitGutter gutter;
    gutter.updateForFile(r.file, QString());
    QVERIFY2(!r.markerExists(), qPrintable("repository program ran: " + r.markerText()));
    QCOMPARE(describe(gutter.changes()), kExpectedChanges);
}

void TestA1GitGutter::statusRunsNoRepoProgram()
{
    EvilRepo r;
    QVERIFY(r.setUp());
    QVERIFY(regression::writeBytes(r.file, kSameSizeText));
    GitStatusDelegate delegate;
    delegate.updateFromRepository(r.repo);
    QVERIFY2(!r.markerExists(), qPrintable("repository program ran: " + r.markerText()));
    QCOMPARE(int(delegate.fileStatus(r.file)), int(GitStatus::Modified));
}

PRIMEEDIT_REGRESSION_MAIN(TestA1GitGutter)
#include "test_a1_git_gutter.moc"
