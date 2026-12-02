#ifndef FILEEXPLORER_H
#define FILEEXPLORER_H

#include <QWidget>
#include <QTreeView>
#include <QFileSystemModel>
#include <QLineEdit>
#include <QToolButton>
#include <QVBoxLayout>
#include <QLabel>
#include <QFutureWatcher>

class GitStatusDelegate;
class QTimer;
struct GitStatusResult;
class QHBoxLayout;

// The folder pane's tree (spec 2026-12-02-folder-pane.md §3.1, §3.6). Its root
// is fixed: only MainWindow::setFolderRoot sets it, and nothing inside the
// pane changes it. There is no root until one is set.
class FileExplorer : public QWidget
{
    Q_OBJECT

public:
    // How a file was activated: a single click (Preview) or a double-click
    // (Pinned). Until preview tabs exist both open a normal tab.
    enum class Mode { Preview, Pinned };
    Q_ENUM(Mode)

    explicit FileExplorer(QWidget *parent = nullptr);
    ~FileExplorer() override;

    // A path that is not a folder is kept as the root and shown as
    // "Folder not found: <path>", with the tree hidden (§3.5).
    void setRootPath(const QString &path);
    // No root: the tree is hidden and the path label says so.
    void clearRoot();
    QString rootPath() const;
    // A file was saved: when it lies under the root, the git markers are
    // read again 500 ms after the last such save (spec §3.6 Refresh).
    void noteFileSaved(const QString &path);

    void setFilter(const QString &filter);

signals:
    void fileActivated(const QString &filePath, FileExplorer::Mode mode);
    // The Open Folder button: the window asks for the folder and sets it.
    void openFolderRequested();
    void rootPathChanged(const QString &path);

private slots:
    void onItemDoubleClicked(const QModelIndex &index);
    void onItemClicked(const QModelIndex &index);
    void onRefresh();
    void onFilterChanged(const QString &text);
    void applyTheme();

private:
    void setupUi();
    void setupGitStatus();
    void setupButtons(QVBoxLayout *layout);
    void setupTree(QVBoxLayout *layout);
    QToolButton *addButton(QHBoxLayout *row, const QString &icon, const QString &toolTip);
    void updatePathLabel();

    QTreeView *m_treeView;
    QFileSystemModel *m_model;
    GitStatusDelegate *m_gitDelegate;
    // Reports the delegate's background git read. A child, so destroying the
    // explorer deletes it and a late result is never delivered.
    QFutureWatcher<GitStatusResult> *m_gitWatcher;
    QTimer *m_gitRefreshTimer;  // the save debounce
    QLineEdit *m_filterEdit;
    QLabel *m_pathLabel;
    QToolButton *m_openFolderBtn;
    QToolButton *m_refreshBtn;
    QToolButton *m_collapseAllBtn;
    QString m_rootPath;
};

#endif // FILEEXPLORER_H
