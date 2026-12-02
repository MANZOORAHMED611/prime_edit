#include "gitstatusdelegate.h"
#include <QPainter>
#include <QFileSystemModel>
#include <QtConcurrent>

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
    emit statusesChanged();
}

void GitStatusDelegate::updateFromRepository(const QString &root,
                                             QFutureWatcher<GitStatusResult> *watcher)
{
    const quint64 generation = ++m_generation;
    if (root.isEmpty()) {
        clearStatuses();
        return;
    }
    // Values only: the read must never touch this delegate or the model,
    // which the UI thread may destroy while it runs.
    watcher->setFuture(QtConcurrent::run([root, generation] {
        return GitStatusResult{generation, GitStatusReader::read(root)};
    }));
}

bool GitStatusDelegate::applyResult(const GitStatusResult &result)
{
    if (result.generation != m_generation)
        return false;
    m_fileStatuses = result.statuses;
    emit statusesChanged();
    return true;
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
