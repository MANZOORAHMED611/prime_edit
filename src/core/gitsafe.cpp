#include "gitsafe.h"

#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSet>
#include <QTemporaryDir>

namespace {

void startGit(QProcess &proc, const QString &dir, const QStringList &args)
{
    proc.setWorkingDirectory(dir);
    proc.setStandardInputFile(QProcess::nullDevice());
    proc.start(QStringLiteral("git"), GitSafe::hardened(args));
}

int finish(QProcess &proc, QByteArray *out, int timeoutMs)
{
    if (!proc.waitForFinished(timeoutMs)) {
        proc.kill();
        proc.waitForFinished(1000);
        return -1;
    }
    if (proc.exitStatus() != QProcess::NormalExit)
        return -1;
    if (out)
        *out = proc.readAllStandardOutput();
    return proc.exitCode();
}

bool writeFile(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.flush();
}

// Git must not find a repository from the scratch directory: drop variables
// that point it at one and stop discovery at the directory itself.
QProcessEnvironment outsideRepoEnvironment(const QString &dir)
{
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    for (const char *name : {"GIT_DIR", "GIT_WORK_TREE", "GIT_INDEX_FILE", "GIT_COMMON_DIR",
                             "GIT_OBJECT_DIRECTORY", "GIT_NAMESPACE"})
        env.remove(QString::fromLatin1(name));
    env.insert(QStringLiteral("GIT_CEILING_DIRECTORIES"), QFileInfo(dir).absolutePath());
    return env;
}

} // namespace

namespace GitSafe {

QStringList hardened(const QStringList &command)
{
    return QStringList{QStringLiteral("-c"), QStringLiteral("core.fsmonitor=false")} + command;
}

int run(const QString &dir, const QStringList &args, QByteArray *out, int timeoutMs)
{
    QProcess proc;
    startGit(proc, dir, args);
    return finish(proc, out, timeoutMs);
}

// `git config` only reads files, so listing the drivers runs nothing. A driver
// name containing '=' cannot be overridden with -c (git splits at the first
// '='), so that repository gets no status rather than an unsafe one.
QStringList filterOverrides(const QString &dir, bool *ok)
{
    QByteArray names;
    const int code = run(dir, {"config", "-z", "--name-only", "--get-regexp",
                               "^filter\\..*\\.(clean|smudge|process)$"}, &names, 3000);
    *ok = code == 0 || code == 1;  // 1: no filter configured
    QSet<QString> drivers;
    for (const QByteArray &key : names.split('\0')) {
        const int last = key.lastIndexOf('.');
        if (!key.isEmpty() && last > 7)
            drivers.insert(QString::fromUtf8(key.mid(7, last - 7)));
    }
    QStringList options;
    for (const QString &driver : drivers) {
        if (driver.contains(QLatin1Char('=')) || driver.contains(QLatin1Char('\n')))
            *ok = false;
        // An empty command means "no filter"; required=false keeps git from
        // failing when the filter it expected is missing.
        for (const char *setting : {"clean=", "smudge=", "process=", "required=false"})
            options << QStringLiteral("-c")
                    << QStringLiteral("filter.%1.%2").arg(driver, QString::fromLatin1(setting));
    }
    return options;
}

int diffTexts(const QByteArray &oldText, const QByteArray &newText, QByteArray *out)
{
    QTemporaryDir scratch;
    if (!scratch.isValid() || !writeFile(scratch.filePath(QStringLiteral("old")), oldText)
        || !writeFile(scratch.filePath(QStringLiteral("new")), newText))
        return -1;
    QProcess proc;
    proc.setProcessEnvironment(outsideRepoEnvironment(scratch.path()));
    startGit(proc, scratch.path(), {"diff", "--no-color", "--no-ext-diff", "--no-textconv",
                                    "--no-index", "-U0", "--", "old", "new"});
    return finish(proc, out, 5000);
}

} // namespace GitSafe
