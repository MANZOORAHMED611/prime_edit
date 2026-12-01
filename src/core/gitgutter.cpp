#include "gitgutter.h"
#include "gitsafe.h"

#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QRegularExpression>

GitGutter::GitGutter(QObject *parent)
    : QObject(parent)
{
}

QString GitGutter::repoRootFor(const QString &filePath) const
{
    QByteArray out;
    if (GitSafe::run(QFileInfo(filePath).absolutePath(), {"rev-parse", "--show-toplevel"}, &out, 3000) != 0)
        return {};
    return QString::fromUtf8(out).trimmed();
}

void GitGutter::updateForFile(const QString &filePath,
                              const QString &currentContent)
{
    m_filePath = filePath;
    m_changes.clear();
    if (!filePath.isEmpty())
        computeChanges(filePath, currentContent);
    emit gutterUpdated();
}

// Diffs the HEAD blob against the text without ever letting git look at the
// working tree: the blob comes from `git cat-file`, which runs no filter or
// textconv, and the diff runs outside the repository (GitSafe::diffTexts), so
// the repository's config and attributes cannot run programs. Empty content
// means "diff the saved file", as before.
void GitGutter::computeChanges(const QString &filePath, const QString &currentContent)
{
    const QString repoRoot = repoRootFor(filePath);
    if (repoRoot.isEmpty())
        return;
    const QString relPath = QDir(repoRoot).relativeFilePath(filePath);

    QByteArray head;
    if (GitSafe::run(repoRoot, {"cat-file", "blob", "HEAD:" + relPath}, &head, 3000) != 0) {
        // In HEAD but unreadable (a partial clone's missing blob, which GitSafe
        // will not fetch): unknown, so no marks. Not in HEAD: new/untracked,
        // every line of unsaved content is Added.
        QByteArray listed;
        const bool inHead = GitSafe::run(repoRoot, {"ls-tree", "-z", "--name-only", "HEAD", "--", relPath},
                                         &listed, 3000) == 0 && !listed.isEmpty();
        if (!inHead && !currentContent.isEmpty())
            m_changes.append({GitLineChange::Added, 1, int(currentContent.count('\n')) + 1});
        return;
    }

    QByteArray current = currentContent.toUtf8();
    if (currentContent.isEmpty()) {
        QFile file(filePath);
        if (!file.open(QIODevice::ReadOnly))
            return;
        current = file.readAll();
    }
    QByteArray diff;
    const int code = GitSafe::diffTexts(head, current, &diff);
    if (code == 0 || code == 1)  // 1 means "differences found"
        parseDiff(QString::fromUtf8(diff));
}

void GitGutter::parseDiff(const QString &diffOutput)
{
    // Parse @@ -oldStart,oldCount +newStart,newCount @@ headers
    static const QRegularExpression hunkRe(
        R"(^@@ -(\d+)(?:,(\d+))? \+(\d+)(?:,(\d+))? @@)");

    const QStringList lines = diffOutput.split('\n');
    for (const QString &line : lines) {
        QRegularExpressionMatch m = hunkRe.match(line);
        if (!m.hasMatch())
            continue;

        int oldCount = m.captured(2).isEmpty() ? 1 : m.captured(2).toInt();
        int newStart = m.captured(3).toInt();
        int newCount = m.captured(4).isEmpty() ? 1 : m.captured(4).toInt();

        GitLineChange change;
        change.startLine = newStart;

        if (oldCount == 0) {
            // Pure addition
            change.type = GitLineChange::Added;
            change.lineCount = newCount;
        } else if (newCount == 0) {
            // Pure deletion (lines removed after newStart)
            change.type = GitLineChange::Deleted;
            change.lineCount = 0;
        } else {
            // Modification (old lines replaced with new lines)
            change.type = GitLineChange::Modified;
            change.lineCount = newCount;
        }

        m_changes.append(change);
    }
}

GitLineChange::Type GitGutter::lineStatus(int line) const
{
    for (const auto &c : m_changes) {
        if (c.type == GitLineChange::Deleted) {
            // Deletion markers appear at a single line position
            if (line == c.startLine)
                return GitLineChange::Deleted;
        } else {
            if (line >= c.startLine && line < c.startLine + c.lineCount)
                return c.type;
        }
    }
    return GitLineChange::Added; // fallback, caller should use hasChangeAt
}

bool GitGutter::hasChangeAt(int line) const
{
    for (const auto &c : m_changes) {
        if (c.type == GitLineChange::Deleted) {
            if (line == c.startLine)
                return true;
        } else {
            if (line >= c.startLine && line < c.startLine + c.lineCount)
                return true;
        }
    }
    return false;
}
