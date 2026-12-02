#ifndef GITSTATUSDELEGATE_H
#define GITSTATUSDELEGATE_H

#include "core/gitstatusreader.h"

#include <QFutureWatcher>
#include <QHash>
#include <QStyledItemDelegate>
#include <QString>

// One asynchronous read: the delegate's update number when it started, and
// what GitStatusReader::read returned.
struct GitStatusResult {
    quint64 generation = 0;
    QHash<QString, GitStatus> statuses;
};

class GitStatusDelegate : public QStyledItemDelegate
{
    Q_OBJECT

public:
    explicit GitStatusDelegate(QObject *parent = nullptr);

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override;

    // Set Git status for a file
    void setFileStatus(const QString &filePath, GitStatus status);

    // Status recorded for a path; Clean when none was recorded.
    GitStatus fileStatus(const QString &filePath) const
    {
        return m_fileStatuses.value(filePath, GitStatus::Clean);
    }

    // Clear all statuses
    void clearStatuses();

    // Starts reading root's status on a pool thread (git never runs on the
    // UI thread); watcher, owned by the FileExplorer, reports the result,
    // which the owner passes to applyResult. An empty root clears the
    // markers and runs no git at all (C5).
    void updateFromRepository(const QString &root, QFutureWatcher<GitStatusResult> *watcher);

    // Replaces every status with result's, unless an update started after
    // it did (a stale result for an earlier root). Returns whether it applied.
    bool applyResult(const GitStatusResult &result);

signals:
    // The markers changed (cleared, or a result applied): the view repaints.
    void statusesChanged();

private:
    QHash<QString, GitStatus> m_fileStatuses;
    quint64 m_generation = 0;

    QString getStatusSymbol(GitStatus status) const;
    QColor getStatusColor(GitStatus status) const;
};

#endif // GITSTATUSDELEGATE_H
