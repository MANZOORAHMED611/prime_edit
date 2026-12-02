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
class QMenu;

// The folder pane's tree (spec 2026-12-02-folder-pane.md §3.1, §3.6). Its root
// is fixed: only MainWindow::setFolderRoot sets it, and nothing inside the
// pane changes it. There is no root until one is set.
class FileExplorer : public QWidget
{
    Q_OBJECT

public:
    // How a file was activated: a single click (Preview, a preview tab), or
    // a double-click or Return (Pinned, a normal tab).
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
    // §3.4: selects path's row and scrolls it into view, expanding the folders
    // above it, now and again once its folder is listed. Never opens a file
    // (C7). A file outside the root, or hidden by the filter or as a dot
    // file, changes nothing.
    void revealPath(const QString &path);
    // A preview open leaves the keyboard focus in the tree (§3.3 step 5).
    void focusTree();

    // Folder pane Stage 2 (spec 2026-12-02-folder-pane-stage2 §3.1, §4): what
    // a menu entry, F2 or Delete asks the window to do. The pane never runs a
    // file operation or touches a tab itself; MainWindow does
    // (mainwindow_fileops.cpp), because it owns the collect, call, apply order.
    enum class Operation { NewFile, NewFolder, Rename, Trash, OpenContainingFolder, OpenInFileManager, FindInFiles };
    Q_ENUM(Operation)
    // After a successful New or Rename: selects path in the tree, expanding
    // it when expand is set (a new folder). False when the filter or a dot
    // name hides it, so the caller can say so (§3.3, R1-13).
    bool showChangedItem(const QString &path, bool expand);
    // Reads the git markers again soon (after a rename, New or trash).
    void refreshGitMarkers();

protected:
    // Return or Enter on a file opens it pinned (§3.3); `activated` is not
    // used, as it fires on a single click under KDE's single-click setting.
    bool eventFilter(QObject *watched, QEvent *event) override;

signals:
    void fileActivated(const QString &filePath, FileExplorer::Mode mode);
    // The Open Folder button: the window asks for the folder and sets it.
    void openFolderRequested();
    void rootPathChanged(const QString &path);
    // A file operation chosen in the pane. path is the item, or for New the
    // folder that receives it; target is the new path for New and Rename,
    // empty otherwise.
    void operationRequested(FileExplorer::Operation operation, const QString &path, const QString &target);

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
    bool isUnderRoot(const QString &cleanPath) const;
    bool isListed(const QString &cleanPath) const;
    void setupReveal();
    void revealNow();

    // The context menu and its requests (fileexplorer_menu.cpp).
    enum class ItemKind { File, Folder, Root };
    void onContextMenu(const QPoint &pos);
    void addEditEntries(QMenu *menu, const QString &path, ItemKind kind);
    void addPathEntries(QMenu *menu, const QString &path, ItemKind kind);
    bool handleFileOpKey(int key);
    void requestNew(Operation operation, const QString &folder);
    void requestRename(const QString &path);
    void copyToClipboard(const QString &text);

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
    QString m_revealPath;  // a reveal still following the tree's loading
    bool m_revealing = false;  // revealNow is moving the current index
};

#endif // FILEEXPLORER_H
