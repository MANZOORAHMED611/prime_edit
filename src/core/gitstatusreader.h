#ifndef GITSTATUSREADER_H
#define GITSTATUSREADER_H

#include <QHash>
#include <QString>

// A path's git state as the folder pane marks it.
enum class GitStatus {
    Untracked,
    Modified,
    Added,
    Deleted,
    Renamed,
    Conflicted,
    Ignored,
    Clean
};

// Reads `git status` for the folder pane (spec 2026-12-02-folder-pane.md,
// section 3.6). Pure and synchronous: no QObject, no UI types and no shared
// state (GitSafe::run uses a local QProcess), so it is safe on a pool thread.
namespace GitStatusReader {

/// Status of every changed, untracked or ignored path under root, keyed by
/// absolute path under root as given (never the repository's top level,
/// which differs when root is reached through a symlink). Folders above a
/// changed or untracked entry, inside root, are Modified; ignored entries
/// mark no parent. Empty when root is not in a repository or status cannot
/// be run safely (GitSafe: no repository program may run).
QHash<QString, GitStatus> read(const QString &root);

} // namespace GitStatusReader

#endif // GITSTATUSREADER_H
