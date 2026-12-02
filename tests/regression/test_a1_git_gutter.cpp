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
#include "test_a1_git.h"

#include "core/gitgutter.h"
#include "core/gitstatusreader.h"
#include "ui/fileexplorer.h"
#include "ui/gitstatusdelegate.h"

#include <QStandardPaths>
#include <QThreadPool>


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
    void asyncStatusRunsNoRepoProgram();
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
    const QHash<QString, GitStatus> statuses = GitStatusReader::read(r.repo);
    QVERIFY2(!r.markerExists(), qPrintable("repository program ran: " + r.markerText()));
    QCOMPARE(int(statuses.value(r.file, GitStatus::Clean)), int(GitStatus::Modified));
}

// The pane's real path: FileExplorer runs the reader on a pool thread and
// applies the result when it finishes. The untracked file proves status ran.
void TestA1GitGutter::asyncStatusRunsNoRepoProgram()
{
    EvilRepo r;
    QVERIFY(r.setUp());
    QVERIFY(regression::writeBytes(r.file, kSameSizeText));
    const QString untracked = r.repoDir.filePath(QStringLiteral("u.dat"));
    QVERIFY(regression::writeBytes(untracked, "u\n"));
    FileExplorer explorer;
    GitStatusDelegate *delegate = explorer.findChild<GitStatusDelegate *>();
    QVERIFY(delegate);
    explorer.setRootPath(r.repo);
    QTRY_COMPARE_WITH_TIMEOUT(int(delegate->fileStatus(untracked)), int(GitStatus::Untracked), 20000);
    QThreadPool::globalInstance()->waitForDone();
    QVERIFY2(!r.markerExists(), qPrintable("repository program ran: " + r.markerText()));
    QCOMPARE(int(delegate->fileStatus(r.file)), int(GitStatus::Modified));
}

PRIMEEDIT_REGRESSION_MAIN(TestA1GitGutter)
#include "test_a1_git_gutter.moc"
