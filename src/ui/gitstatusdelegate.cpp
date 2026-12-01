#include "gitstatusdelegate.h"
#include "core/gitsafe.h"
#include <QPainter>
#include <QFileSystemModel>
#include <QProcess>
#include <QDir>
#include <QFileInfo>

GitStatusDelegate::GitStatusDelegate(QObject *parent)
    : QStyledItemDelegate(parent)
{
}

void GitStatusDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option,
                               const QModelIndex &index) const
{
    // Draw the standard item
    QStyledItemDelegate::paint(painter, option, index);

    // Get file path
    const QFileSystemModel *fsModel = qobject_cast<const QFileSystemModel*>(index.model());
    if (!fsModel) return;

    QString filePath = fsModel->filePath(index);
    if (filePath.isEmpty()) return;

    // Check if we have status for this file
    if (!m_fileStatuses.contains(filePath)) return;

    GitStatus status = m_fileStatuses[filePath];
    if (status == GitStatus::Clean) return; // Don't show anything for clean files

    // Draw status indicator
    painter->save();

    QString symbol = getStatusSymbol(status);
    QColor color = getStatusColor(status);

    // Draw in the left margin
    QRect statusRect = option.rect;
    statusRect.setLeft(statusRect.left() + 2);
    statusRect.setWidth(16);

    painter->setPen(color);
    QFont font = painter->font();
    font.setBold(true);
    font.setPointSize(font.pointSize() - 1);
    painter->setFont(font);

    painter->drawText(statusRect, Qt::AlignLeft | Qt::AlignVCenter, symbol);

    painter->restore();
}

void GitStatusDelegate::setFileStatus(const QString &filePath, GitStatus status)
{
    m_fileStatuses[filePath] = status;
}

void GitStatusDelegate::clearStatuses()
{
    m_fileStatuses.clear();
}

namespace {

// `git status --porcelain` output for repoPath, or a null array when it is not
// a repository or status cannot be run safely. Runs whenever the explorer
// shows a folder, so the repository's config must not run programs (GitSafe):
// no hooks, no fsmonitor, no repository clean filters, and no recursion into
// submodules, whose own config would apply there.
QByteArray readStatus(const QString &repoPath)
{
    if (GitSafe::run(repoPath, {"rev-parse", "--git-dir"}, nullptr, 1000) != 0)
        return QByteArray();
    bool overridable = false;
    const QStringList noFilters = GitSafe::filterOverrides(repoPath, &overridable);
    if (!overridable)
        return QByteArray();
    QByteArray out;
    const QStringList status{"status", "--porcelain", "--ignored", "--ignore-submodules=all"};
    if (GitSafe::run(repoPath, noFilters + status, &out, 5000) != 0)
        return QByteArray();
    return out;
}

// X = index status, Y = working tree status.
GitStatus statusFromCode(const QString &statusCode)
{
    if (statusCode == "??")
        return GitStatus::Untracked;
    if (statusCode == "!!")
        return GitStatus::Ignored;
    if (statusCode.contains('A'))
        return GitStatus::Added;
    if (statusCode.contains('M'))
        return GitStatus::Modified;
    if (statusCode.contains('D'))
        return GitStatus::Deleted;
    if (statusCode.contains('R'))
        return GitStatus::Renamed;
    if (statusCode.contains('U') || statusCode == "DD" || statusCode == "AA")
        return GitStatus::Conflicted;
    return GitStatus::Clean;
}

} // namespace

void GitStatusDelegate::updateFromRepository(const QString &repoPath)
{
    clearStatuses();
    const QStringList lines = QString::fromUtf8(readStatus(repoPath)).split('\n', Qt::SkipEmptyParts);
    for (const QString &line : lines) {
        if (line.length() >= 4)
            recordStatusLine(repoPath, line);
    }
}

// One porcelain line, "XY filename"; parent directories are marked as having
// changes.
void GitStatusDelegate::recordStatusLine(const QString &repoPath, const QString &line)
{
    QString fileName = line.mid(3);
    if (fileName.startsWith('"') && fileName.endsWith('"'))
        fileName = fileName.mid(1, fileName.length() - 2);

    const QString fullPath = QDir(repoPath).absoluteFilePath(fileName);
    setFileStatus(fullPath, statusFromCode(line.left(2)));

    QString dirPath = QFileInfo(fullPath).absolutePath();
    while (dirPath.startsWith(repoPath) && dirPath != repoPath) {
        if (!m_fileStatuses.contains(dirPath))
            setFileStatus(dirPath, GitStatus::Modified);
        QDir dir(dirPath);
        if (!dir.cdUp())
            break;
        dirPath = dir.absolutePath();
    }
}

QString GitStatusDelegate::getStatusSymbol(GitStatus status) const
{
    switch (status) {
    case GitStatus::Untracked:
        return "?";
    case GitStatus::Modified:
        return "M";
    case GitStatus::Added:
        return "+";
    case GitStatus::Deleted:
        return "-";
    case GitStatus::Renamed:
        return "R";
    case GitStatus::Conflicted:
        return "!";
    case GitStatus::Ignored:
        return "◌";
    case GitStatus::Clean:
    default:
        return "";
    }
}

QColor GitStatusDelegate::getStatusColor(GitStatus status) const
{
    switch (status) {
    case GitStatus::Untracked:
        return QColor(73, 190, 170);  // Teal
    case GitStatus::Modified:
        return QColor(227, 200, 0);    // Yellow
    case GitStatus::Added:
        return QColor(65, 185, 45);    // Green
    case GitStatus::Deleted:
        return QColor(229, 57, 53);    // Red
    case GitStatus::Renamed:
        return QColor(100, 170, 255);  // Blue
    case GitStatus::Conflicted:
        return QColor(255, 100, 100);  // Bright Red
    case GitStatus::Ignored:
        return QColor(100, 100, 100);  // Gray
    case GitStatus::Clean:
    default:
        return QColor(200, 200, 200);  // Light gray
    }
}
