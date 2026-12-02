#include "gitstatusreader.h"

#include "gitsafe.h"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QList>
#include <QStringList>

namespace {

using StatusMap = QHash<QString, GitStatus>;

// The root's path below the repository's top level, with a trailing '/'
// ("" at the top level). False when root is not inside a work tree.
bool showPrefix(const QString &root, QByteArray *prefix)
{
    if (GitSafe::run(root, {"rev-parse", "--show-prefix"}, prefix, 1000) != 0)
        return false;
    if (prefix->endsWith('\n'))
        prefix->chop(1);
    return true;
}

// `git status -z` for root only, or empty when root is not in a repository or
// status cannot be run safely. The repository's config must not run programs
// (GitSafe): no hooks, no fsmonitor, no repository clean filters, and no
// recursion into submodules, whose own config would apply there.
// --no-optional-locks is a global option and must come before `status` (git
// 2.34 rejects it after); it keeps a background read from taking index.lock,
// so it can never make the user's own commit fail.
QByteArray readStatus(const QString &root, QByteArray *prefix)
{
    if (!showPrefix(root, prefix))
        return QByteArray();
    bool overridable = false;
    const QStringList noFilters = GitSafe::filterOverrides(root, &overridable);
    if (!overridable)
        return QByteArray();
    const QStringList status{"--no-optional-locks", "status", "--porcelain=v1", "-z",
                             "--ignored", "--ignore-submodules=all", "--", "."};
    QByteArray out;
    if (GitSafe::run(root, noFilters + status, &out, 5000) != 0)
        return QByteArray();
    return out;
}

// X = index status, Y = working tree status. Conflicts first: "AA" and "DD"
// hold letters that would otherwise read as a plain addition or deletion.
GitStatus statusFromCode(const QByteArray &xy)
{
    if (xy == "??")
        return GitStatus::Untracked;
    if (xy == "!!")
        return GitStatus::Ignored;
    if (xy.contains('U') || xy == "DD" || xy == "AA")
        return GitStatus::Conflicted;
    if (xy.contains('A') || xy.contains('C'))
        return GitStatus::Added;
    if (xy.contains('M') || xy.contains('T'))  // T: typechange (file <-> symlink)
        return GitStatus::Modified;
    if (xy.contains('D'))
        return GitStatus::Deleted;
    if (xy.contains('R'))
        return GitStatus::Renamed;
    return GitStatus::Clean;
}

// Marks each folder above path that lies inside root as Modified, unless the
// folder has a status of its own.
void markParents(StatusMap &map, const QString &root, QString path)
{
    for (;;) {
        const int slash = path.lastIndexOf(QLatin1Char('/'));
        if (slash <= root.size())
            return;
        path.truncate(slash);
        if (!map.contains(path))
            map.insert(path, GitStatus::Modified);
    }
}

// One entry: path is relative to the top level, with a trailing '/' for a
// folder git did not descend into (untracked or ignored as a whole).
void recordEntry(StatusMap &map, const QString &root, const QByteArray &prefix,
                 const QByteArray &xy, QByteArray path)
{
    if (path.endsWith('/'))
        path.chop(1);
    if (!path.startsWith(prefix) || path.size() == prefix.size())
        return;  // outside the root, or the root itself
    path.remove(0, prefix.size());
    const QString base = root.endsWith(QLatin1Char('/')) ? root : root + QLatin1Char('/');
    const QString full = base + QFile::decodeName(path);
    const GitStatus status = statusFromCode(xy);
    map.insert(full, status);
    if (status != GitStatus::Ignored && status != GitStatus::Clean)  // Clean: a code not known
        markParents(map, root, full);
}

// Records are NUL-terminated "XY path"; a rename or copy record is followed
// by one more field, its source path, which is not an entry of its own.
StatusMap parse(const QByteArray &out, const QString &root, const QByteArray &prefix)
{
    StatusMap map;
    const QList<QByteArray> fields = out.split('\0');
    for (int i = 0; i < fields.size(); ++i) {
        const QByteArray &field = fields.at(i);
        if (field.size() < 4 || field.at(2) != ' ')
            continue;
        const QByteArray xy = field.left(2);
        recordEntry(map, root, prefix, xy, field.mid(3));
        if (xy.contains('R') || xy.contains('C'))
            ++i;
    }
    return map;
}

} // namespace

namespace GitStatusReader {

QHash<QString, GitStatus> read(const QString &root)
{
    if (root.isEmpty())
        return {};  // GitSafe::run would use the process's own working directory
    const QString cleanRoot = QDir::cleanPath(root);
    QByteArray prefix;
    const QByteArray out = readStatus(cleanRoot, &prefix);
    return parse(out, cleanRoot, prefix);
}

} // namespace GitStatusReader
