// The folder pane (spec 2026-12-02-folder-pane.md §3.1, §3.2): a "Folder" dock
// on the left holding one FileExplorer, View > Folder Pane, File > Open
// Folder... and File > Close Folder. Every route that sets the root goes
// through setFolderRoot.
#include "mainwindow.h"
#include "fileexplorer.h"
#include "core/documentmanager.h"

#include <QAction>
#include <QDir>
#include <QDockWidget>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>

#include <functional>

namespace {

// Runs onClose when the watched widget gets a close event: the dock's own
// close button. A hide() from code sends none.
class CloseWatcher : public QObject
{
public:
    CloseWatcher(QObject *parent, std::function<void()> onClose)
        : QObject(parent), m_onClose(std::move(onClose)) {}

protected:
    bool eventFilter(QObject *, QEvent *event) override
    {
        if (event->type() == QEvent::Close) m_onClose();
        return false;
    }

private:
    std::function<void()> m_onClose;
};

} // namespace

// Created hidden. Shown with the Markdown Outline dock, the two stack in the
// left area (addDockWidget's default); they are not tabified.
void MainWindow::setupFolderPane()
{
    m_folderExplorer = new FileExplorer(this);
    m_folderPaneDock = new QDockWidget(tr("Folder"), this);
    m_folderPaneDock->setObjectName(QStringLiteral("folderPaneDock"));
    m_folderPaneDock->setWidget(m_folderExplorer);
    m_folderPaneDock->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);
    addDockWidget(Qt::LeftDockWidgetArea, m_folderPaneDock);
    m_folderPaneDock->hide();
    // Only View > Folder Pane shows the pane: the dock's own toggle (listed by
    // createPopupMenu on a right-click) would bypass its intent and dialog.
    m_folderPaneDock->toggleViewAction()->setVisible(false);
    m_folderPaneDock->installEventFilter(new CloseWatcher(m_folderPaneDock, [this]() {
        m_folderPaneAction->setChecked(false);
    }));

    connect(m_folderExplorer, &FileExplorer::openFolderRequested, this, &MainWindow::openFolder);
    connect(&DocumentManager::instance(), &DocumentManager::documentSaved, m_folderExplorer,
            &FileExplorer::noteFileSaved);
    connect(m_folderExplorer, &FileExplorer::fileActivated, this,
            [this](const QString &path, FileExplorer::Mode mode) {
                openFromFolderPane(path, mode == FileExplorer::Mode::Pinned);
            });
    setupFolderActions();
    setupFileOperations();  // Stage 2: the pane's menu and missing files
}

// File > Open Folder... and Close Folder, right after Open Recent, and
// View > Folder Pane, first of the panels (before Document Map). No shortcut:
// Ctrl+Shift+E is Evaluate Selection.
void MainWindow::setupFolderActions()
{
    const QList<QAction *> fileItems = m_fileMenu->actions();
    QAction *afterRecent = fileItems.value(fileItems.indexOf(m_recentFilesMenu->menuAction()) + 1);
    auto *openFolderAction = new QAction(tr("Open Fol&der..."), this);
    openFolderAction->setObjectName(QStringLiteral("openFolderAction"));
    connect(openFolderAction, &QAction::triggered, this, &MainWindow::openFolder);
    m_closeFolderAction = new QAction(tr("Close Folder"), this);
    m_closeFolderAction->setObjectName(QStringLiteral("closeFolderAction"));
    m_closeFolderAction->setEnabled(false);
    connect(m_closeFolderAction, &QAction::triggered, this, &MainWindow::closeFolder);
    m_fileMenu->insertActions(afterRecent, {openFolderAction, m_closeFolderAction});

    m_folderPaneAction = new QAction(tr("Folder &Pane"), this);
    m_folderPaneAction->setObjectName(QStringLiteral("folderPaneAction"));
    m_folderPaneAction->setCheckable(true);
    connect(m_folderPaneAction, &QAction::triggered, this, &MainWindow::onFolderPaneTriggered);
    m_viewMenu->insertAction(m_documentMapDock->toggleViewAction(), m_folderPaneAction);
}

void MainWindow::setFolderRoot(const QString &path, bool show)
{
    if (path.isEmpty()) {
        closeFolder();
        return;
    }
    m_folderExplorer->setRootPath(QDir::cleanPath(path));
    m_closeFolderAction->setEnabled(true);
    if (show) {
        m_folderPaneAction->setChecked(true);
        m_folderPaneDock->show();
    }
}

QString MainWindow::folderRoot() const
{
    return m_folderExplorer->rootPath();
}

void MainWindow::closeFolder()
{
    m_folderExplorer->clearRoot();
    m_closeFolderAction->setEnabled(false);
    m_folderPaneAction->setChecked(false);
    m_folderPaneDock->hide();
}

void MainWindow::openFolder()
{
    const QString dir = askForFolder();
    if (!dir.isEmpty()) {
        setFolderRoot(dir, true);
    }
}

// The dialog starts in the current root, or else in the home folder.
QString MainWindow::askForFolder()
{
    const QString start = folderRoot().isEmpty() ? QDir::homePath() : folderRoot();
    return QFileDialog::getExistingDirectory(this, tr("Open Folder"), start);
}

// The user toggled View > Folder Pane. Checking it with no root asks for a
// folder first; cancelling that unchecks it again. Checked but hidden (a
// missing folder restored with the pane wanted) means the click shows it.
// isHidden, not !isVisible: a dock tabified behind another is not visible
// but is shown, and the click must hide it (Umar R-m1, F1 gate).
void MainWindow::onFolderPaneTriggered(bool checked)
{
    if (!checked && !folderRoot().isEmpty() && m_folderPaneDock->isHidden()) {
        m_folderPaneAction->setChecked(true);
        m_folderPaneDock->show();
        m_folderPaneDock->raise();  // in front of any dock it is tabified with
        return;
    }
    if (checked && folderRoot().isEmpty()) {
        const QString dir = askForFolder();
        if (dir.isEmpty()) {
            m_folderPaneAction->setChecked(false);
            return;
        }
        setFolderRoot(dir, true);
        return;
    }
    m_folderPaneDock->setVisible(checked);
}

// §3.2: the receiver tests each path itself. The last folder wins; it is set
// before the files open, synchronously, so main.cpp has applied it before
// setSessionAutosaveEnabled(true) takes the session baseline.
void MainWindow::openLaunchPaths(const QStringList &paths, const OpenOptions &options)
{
    QString folder;
    QStringList files;
    for (const QString &path : paths) {
        if (QFileInfo(path).isDir()) folder = path;
        else files << path;
    }
    if (!folder.isEmpty()) {
        setFolderRoot(folder, true);
    }
    for (const QString &file : files) {
        applyOpenOptions(openFile(file), options);
    }
    if (files.isEmpty() && options.line > 0) {
        goToLine(options.line);
    }
}

void MainWindow::openDroppedPath(const QString &path)
{
    if (QFileInfo(path).isDir()) {
        setFolderRoot(path, true);
    } else {
        openFile(path);
    }
}
