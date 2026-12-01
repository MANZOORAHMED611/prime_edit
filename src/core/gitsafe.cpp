#include "gitsafe.h"

#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSet>
#include <QTemporaryDir>

namespace {

// No lazy fetch of missing objects in a partial clone and no transport at
// all: a fetch would run the repository's remote helper (ext:: URL,
// remote.<name>.uploadpack). The repository's own protocol.<name>.allow
// beats `-c protocol.allow=never`, but not GIT_ALLOW_PROTOCOL, which allows
// only the listed protocols; "none" names none.
QProcessEnvironment gitEnvironment()
{
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("GIT_NO_LAZY_FETCH"), QStringLiteral("1"));
    env.insert(QStringLiteral("GIT_ALLOW_PROTOCOL"), QStringLiteral("none"));
    return env;
}

void startGit(QProcess &proc, const QString &dir, const QStringList &args)
{
    if (proc.processEnvironment().isEmpty())
        proc.setProcessEnvironment(gitEnvironment());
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
    QProcessEnvironment env = gitEnvironment();
    for (const char *name : {"GIT_DIR", "GIT_WORK_TREE", "GIT_INDEX_FILE", "GIT_COMMON_DIR",
                             "GIT_OBJECT_DIRECTORY", "GIT_NAMESPACE"})
        env.remove(QString::fromLatin1(name));
    env.insert(QStringLiteral("GIT_CEILING_DIRECTORIES"), QFileInfo(dir).absolutePath());
    return env;
}

} // namespace

namespace GitSafe {

// core.fsmonitor is emptied, not set to false: git 2.34 reads it as a hook
// path and would run a program named "false" found through PATH, with the
// repository as cwd. Empty means "off" in every git version. Hooks go to
// /dev/null because status rewrites the index and runs post-index-change.
QStringList hardened(const QStringList &command)
{
    return QStringList{QStringLiteral("-c"), QStringLiteral("core.fsmonitor="),
                       QStringLiteral("-c"), QStringLiteral("core.hooksPath=/dev/null")}
        + command;
}

int run(const QString &dir, const QStringList &args, QByteArray *out, int timeoutMs)
{
    QProcess proc;
    startGit(proc, dir, args);
    return finish(proc, out, timeoutMs);
}

// `git config` only reads files, so listing the drivers runs nothing. Only
// drivers defined by the repository (local/worktree scope, includes from it
// count as local) are emptied: the user's own global or system drivers, such
// as git-lfs, are trusted and must keep working or their files show as
// Modified. A driver name containing '=' cannot be overridden with -c (git
// splits at the first '='), so that repository gets no status rather than an
// unsafe one. Needs git 2.26+ for --show-scope; older git fails the listing,
// which also means no status.
QStringList filterOverrides(const QString &dir, bool *ok)
{
    QByteArray listing;
    const int code = run(dir, {"config", "-z", "--show-scope", "--name-only", "--get-regexp",
                               "^filter\\..*\\.(clean|smudge|process)$"}, &listing, 3000);
    *ok = code == 0 || code == 1;  // 1: no filter configured
    const QList<QByteArray> fields = listing.split('\0');
    QSet<QString> drivers;
    for (int i = 0; i + 1 < fields.size(); i += 2) {
        const QByteArray &scope = fields[i];
        const QByteArray &key = fields[i + 1];
        const int last = key.lastIndexOf('.');
        if (scope != "system" && scope != "global" && scope != "command" && last > 7)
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
    // --ignore-cr-at-eol: the blob of a `text eol=crlf` file holds LF while
    // the editor holds CRLF; the gutter marks content changes, not EOL style.
    startGit(proc, scratch.path(), {"diff", "--no-color", "--no-ext-diff", "--no-textconv",
                                    "--ignore-cr-at-eol", "--no-index", "-U0", "--", "old", "new"});
    return finish(proc, out, 5000);
}

} // namespace GitSafe
