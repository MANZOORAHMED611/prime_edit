#pragma once

// Shared fixture for the A1 git suites (test_a1_git_gutter, test_a1_git_vectors):
// a committed repository whose config and attributes name hostile programs
// that append to a marker file outside the repository. Included by exactly one
// translation unit per suite, so the anonymous namespace is deliberate.

#include "support.h"

#include "core/gitgutter.h"

#include <QDateTime>
#include <QFile>
#include <QProcess>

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
    // Committed but unarmed: for tests that arm one vector on their own.
    bool setUpPlain() { return outside.isValid() && repoDir.isValid() && scripts() && commit(); }
    bool config(const QString &key, const QString &value) { return runGit(repo, {"config", key, value}) == 0; }
    bool markerExists() const { return QFile::exists(marker); }
    QString markerText() const { return QString::fromLocal8Bit(regression::readBytes(marker)); }
};

// Moves a file's mtime without touching its content, so the next refresh
// sees a stat change, rehashes the file and rewrites the index.
inline bool touchMtime(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadWrite)
        && f.setFileTime(QDateTime::currentDateTime().addSecs(-3600), QFileDevice::FileModificationTime);
}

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
