#ifndef GITSAFE_H
#define GITSAFE_H

#include <QByteArray>
#include <QString>
#include <QStringList>

// Git commands PrimeEdit runs on its own (the gutter after each edit, the file
// explorer's status, the status-bar branch) must not let the repository being
// looked at run programs. A cloned repository controls its .gitattributes, and
// anything able to write its .git/config (an unpacked archive, a shared
// checkout) controls that too; git honours both by running core.fsmonitor,
// diff.external, diff drivers, textconv and clean filters. The user never asked
// for any of that, so these helpers switch every such hook off.
//
// The commit dialog's status listing and diff preview use these too: they run
// when the dialog merely opens. Staging, committing and switching branch keep
// plain git behaviour on purpose (hooks, filters): they are the user running git.
namespace GitSafe {

/// Global options that go before every automatic git command: no fsmonitor
/// (any command that reads the index would run it) and no hooks (status
/// rewrites the index, which runs post-index-change).
QStringList hardened(const QStringList &command);

/// Runs `git <hardened(args)>` in dir with stdin closed, lazy fetch off and no
/// transport protocol allowed. Returns the exit code,
/// or -1 if git did not start or finish within timeoutMs. stdout goes to *out
/// when out is non-null.
int run(const QString &dir, const QStringList &args, QByteArray *out, int timeoutMs);

/// `-c` options that empty every filter driver the repository's own config
/// (local/worktree scope) defines, so
/// commands that hash working-tree files (status) run no clean filter. Sets
/// *ok to false when the overrides cannot be expressed or read; the caller must
/// then not run the command.
QStringList filterOverrides(const QString &dir, bool *ok);

/// `git diff --no-index -U0` of two texts, run in a fresh empty directory
/// outside every repository, so no repository config or attribute applies.
/// Returns git's exit code (0 same, 1 different) or -1; the diff goes to *out.
int diffTexts(const QByteArray &oldText, const QByteArray &newText, QByteArray *out);

} // namespace GitSafe

#endif // GITSAFE_H
