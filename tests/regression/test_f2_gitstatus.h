#pragma once

// Shared by the two halves of test_f2_gitstatus (500-line limit): scratch
// repositories, the PATH shim in front of git, and the test class.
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

inline int git(const QString &dir, const QStringList &args)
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

inline bool write(const QString &path, const QByteArray &bytes)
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

inline GitStatus statusOf(const QHash<QString, GitStatus> &map, const QString &path)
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

inline int statusRuns(const QString &countFile)
{
    return regression::readBytes(countFile).count('\n');
}

inline GitStatusDelegate *delegateOf(FileExplorer &explorer)
{
    return explorer.findChild<GitStatusDelegate *>();
}

inline QString canonical(const QString &path)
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
    // test_f2_gitstatus_refresh.cpp
    void closeFolderWhileReadRunsDropsResult();
    void missingRootStartsNoStatus();
    void staleFinishDoesNotBlockOnNewRead();
    void typechangeIsModified();
    void clearingRootRepaints();
    void savesUnderRootAreDebounced();
    void saveOutsideRootRunsNoStatus();
    void saveAsIntoRootRefreshes();
};
