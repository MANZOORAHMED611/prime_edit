// The menu bar (setupMenus) with the File, Edit, Search and View menus; the
// other menus are in mainwindow_menus_tools.cpp. Also Open Recent and the
// command palette, whose entries are read from these menus.
#include "mainwindow.h"
#include "ui/untrustedtext.h"
#include "markdownmode.h"
#include "editor.h"
#include "searchdialog.h"
#include "commandpalette.h"
#include "core/documentmanager.h"
#include "utils/fileutils.h"
#include "utils/settings.h"

#include <QAction>

void MainWindow::setupMenus()
{
    setupFileMenu();
    setupEditMenu();
    setupSearchMenu();
    setupViewMenu();
    setupEncodingMenu();
    setupLanguageMenu();
    setupSettingsMenu();
    setupToolsMenu();
    setupMacroMenu();
    setupRunMenu();
    setupGitMenu();
    setupPluginsMenu();
    setupWindowMenu();  // dynamically populated (mainwindow_tabs.cpp)
    setupHelpMenu();
}

void MainWindow::setupFileMenu()
{
    m_fileMenu = menuBar()->addMenu(tr("&File"));

    QAction *newAction = m_fileMenu->addAction(tr("&New"), this, &MainWindow::newFile);
    newAction->setShortcut(QKeySequence::New);

    QAction *openAction = m_fileMenu->addAction(tr("&Open..."), this, [this]() { openFile(); });
    openAction->setShortcut(QKeySequence::Open);

    m_recentFilesMenu = m_fileMenu->addMenu(tr("Open &Recent"));
    updateRecentFilesMenu();

    QAction *openRemoteAction = m_fileMenu->addAction(
        tr("Open Re&mote..."), this, &MainWindow::openRemoteFile);
    openRemoteAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_O));

    m_fileMenu->addSeparator();

    m_actions.save = m_fileMenu->addAction(tr("&Save"), this, &MainWindow::saveFile);
    m_actions.save->setShortcut(QKeySequence::Save);

    m_actions.saveAs = m_fileMenu->addAction(tr("Save &As..."), this, &MainWindow::saveFileAs);
    m_actions.saveAs->setShortcut(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_S));

    m_actions.saveAll = m_fileMenu->addAction(tr("Save A&ll"), this, &MainWindow::saveAllFiles);
    m_actions.saveAll->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_S));

    QAction *reloadAction = m_fileMenu->addAction(tr("Reload from Disk"), this, &MainWindow::reloadFromDisk);
    reloadAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_R));

    m_fileMenu->addSeparator();

    m_actions.close = m_fileMenu->addAction(tr("&Close"), this, [this]() { closeFile(); });
    m_actions.close->setShortcut(QKeySequence::Close);

    m_fileMenu->addAction(tr("Close All"), this, &MainWindow::closeAllFiles);
    setupCloseMultipleMenu();

    m_fileMenu->addSeparator();

    m_actions.print = m_fileMenu->addAction(tr("&Print..."), this, &MainWindow::printFile);
    m_actions.print->setShortcut(QKeySequence::Print);

    m_fileMenu->addSeparator();

    QAction *exitAction = m_fileMenu->addAction(tr("E&xit"), this, &QWidget::close);
    exitAction->setShortcut(QKeySequence::Quit);
}

void MainWindow::setupEditMenu()
{
    m_editMenu = menuBar()->addMenu(tr("&Edit"));

    m_actions.undo = m_editMenu->addAction(tr("&Undo"), this, &MainWindow::undo);
    m_actions.undo->setShortcut(QKeySequence::Undo);

    m_actions.redo = m_editMenu->addAction(tr("&Redo"), this, &MainWindow::redo);
    m_actions.redo->setShortcut(QKeySequence::Redo);

    m_editMenu->addSeparator();

    m_actions.cut = m_editMenu->addAction(tr("Cu&t"), this, &MainWindow::cut);
    m_actions.cut->setShortcut(QKeySequence::Cut);

    m_actions.copy = m_editMenu->addAction(tr("&Copy"), this, &MainWindow::copy);
    m_actions.copy->setShortcut(QKeySequence::Copy);

    m_actions.paste = m_editMenu->addAction(tr("&Paste"), this, &MainWindow::paste);
    m_actions.paste->setShortcut(QKeySequence::Paste);

    m_editMenu->addSeparator();

    QAction *selectAllAction = m_editMenu->addAction(tr("Select &All"), this, &MainWindow::selectAll);
    selectAllAction->setShortcut(QKeySequence::SelectAll);

    QAction *columnEditorAction = m_editMenu->addAction(tr("Column Editor..."), this, &MainWindow::columnEditor);
    columnEditorAction->setShortcut(QKeySequence(Qt::ALT | Qt::Key_C));
    m_editMenu->addAction(tr("Begin/End Select"), this, &MainWindow::beginEndSelect);  // menu only (Ctrl+Alt+B is taken)

    m_editMenu->addSeparator();

    setupEditLineOperations();
    setupNppEditMenus();  // Convert Case, Blank Operations, EOL Conversion, ...

    m_editMenu->addSeparator();

    m_actions.toggleComment = m_editMenu->addAction(tr("Toggle &Comment"), this, &MainWindow::toggleComment);
    m_actions.toggleComment->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Slash));

    m_editMenu->addSeparator();

    QAction *preferencesAction = m_editMenu->addAction(tr("&Preferences..."), this, &MainWindow::showPreferences);
    preferencesAction->setShortcut(QKeySequence::Preferences);
}

void MainWindow::setupEditLineOperations()
{
    QMenu *lineOpsMenu = m_editMenu->addMenu(tr("&Line Operations"));

    m_actions.duplicateLine = lineOpsMenu->addAction(tr("&Duplicate Line"), this, &MainWindow::duplicateLine);
    m_actions.duplicateLine->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_D));

    m_actions.deleteLine = lineOpsMenu->addAction(tr("De&lete Line"), this, &MainWindow::deleteLine);
    m_actions.deleteLine->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_K));

    QAction *moveLineUpAction = lineOpsMenu->addAction(tr("Move Line &Up"), this, &MainWindow::moveLineUp);
    moveLineUpAction->setShortcut(QKeySequence(Qt::ALT | Qt::Key_Up));

    QAction *moveLineDownAction = lineOpsMenu->addAction(tr("Move Line &Down"), this, &MainWindow::moveLineDown);
    moveLineDownAction->setShortcut(QKeySequence(Qt::ALT | Qt::Key_Down));

    setupLineOperationsMenu(lineOpsMenu);
}

void MainWindow::setupSearchMenu()
{
    m_searchMenu = menuBar()->addMenu(tr("&Search"));

    m_actions.find = m_searchMenu->addAction(tr("&Find..."), this, &MainWindow::find);
    m_actions.find->setShortcut(QKeySequence::Find);

    QAction *findNextAction = m_searchMenu->addAction(tr("Find &Next"), this, &MainWindow::findNext);
    findNextAction->setShortcut(QKeySequence::FindNext);

    QAction *findPrevAction = m_searchMenu->addAction(tr("Find &Previous"), this, &MainWindow::findPrevious);
    findPrevAction->setShortcut(QKeySequence::FindPrevious);

    m_actions.replace = m_searchMenu->addAction(tr("&Replace..."), this, &MainWindow::replace);
    m_actions.replace->setShortcut(QKeySequence::Replace);

    QAction *findInFilesAction = m_searchMenu->addAction(tr("Find in &Files..."));
    findInFilesAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_F));
    connect(findInFilesAction, &QAction::triggered, this, [this]() {
        find();
        if (m_searchDialog) m_searchDialog->showTab(2);
    });

    QAction *incrementalSearchAction = m_searchMenu->addAction(tr("&Incremental Search"));
    incrementalSearchAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_I));
    connect(incrementalSearchAction, &QAction::triggered, this, &MainWindow::showIncrementalSearch);

    m_searchMenu->addSeparator();

    m_searchMenu->addAction(tr("&Go to Line..."), this, &MainWindow::goToLineDialog);

    m_searchMenu->addSeparator();

    // Bookmarks
    m_actions.toggleBookmark = m_searchMenu->addAction(tr("Toggle &Bookmark"), this, &MainWindow::toggleBookmark);
    m_actions.toggleBookmark->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_F2));

    m_actions.nextBookmark = m_searchMenu->addAction(tr("&Next Bookmark"), this, &MainWindow::nextBookmark);
    m_actions.nextBookmark->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_F2));

    m_actions.prevBookmark = m_searchMenu->addAction(tr("&Previous Bookmark"), this, &MainWindow::previousBookmark);
    m_actions.prevBookmark->setShortcut(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_F2));

    m_actions.clearBookmarks = m_searchMenu->addAction(tr("Clear All Book&marks"), this, &MainWindow::clearAllBookmarks);
    setupNppSearchMenu();  // Select and Find, braces, bookmarked-line operations
}

void MainWindow::setupViewMenu()
{
    m_viewMenu = menuBar()->addMenu(tr("&View"));

    m_actions.wordWrap = m_viewMenu->addAction(tr("&Word Wrap"));
    m_actions.wordWrap->setCheckable(true);
    m_actions.wordWrap->setChecked(Settings::instance().wordWrap());
    connect(m_actions.wordWrap, &QAction::toggled, this, &MainWindow::toggleWordWrap);

    QAction *lineNumbersAction = m_viewMenu->addAction(tr("&Line Numbers"));
    lineNumbersAction->setCheckable(true);
    lineNumbersAction->setChecked(Settings::instance().showLineNumbers());
    connect(lineNumbersAction, &QAction::toggled, this, &MainWindow::toggleLineNumbers);

    QAction *terminalAction = m_viewMenu->addAction(tr("&Terminal"));
    terminalAction->setCheckable(true);
    terminalAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Apostrophe));
    connect(terminalAction, &QAction::toggled, this, &MainWindow::toggleTerminal);

    m_viewMenu->addSeparator();

    m_actions.zoomIn = m_viewMenu->addAction(tr("Zoom &In"), this, &MainWindow::zoomIn);
    m_actions.zoomIn->setShortcut(QKeySequence::ZoomIn);

    m_actions.zoomOut = m_viewMenu->addAction(tr("Zoom &Out"), this, &MainWindow::zoomOut);
    m_actions.zoomOut->setShortcut(QKeySequence::ZoomOut);

    QAction *resetZoomAction = m_viewMenu->addAction(tr("&Reset Zoom"), this, &MainWindow::resetZoom);
    resetZoomAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_0));

    m_viewMenu->addSeparator();

    QAction *alwaysOnTopAction = m_viewMenu->addAction(tr("Always on &Top"));
    alwaysOnTopAction->setCheckable(true);
    connect(alwaysOnTopAction, &QAction::toggled, this, &MainWindow::toggleAlwaysOnTop);

    setupShowSymbolActions();  // Whitespace, End of Line, Indent Guide, Wrap Symbol

    m_viewMenu->addSeparator();

    setupFoldActions();  // Fold All, Unfold All, the current-level commands

    m_viewMenu->addSeparator();

    m_viewMenu->addAction(tr("Summary..."), this, &MainWindow::showSummary);

    setupViewWindowActions();
}

// Panels, Markdown, full screen and the split view.
void MainWindow::setupViewWindowActions()
{
    m_viewMenu->addSeparator();

    setupPanelMenuItems();

    QAction *markdownPreviewAction = m_viewMenu->addAction(tr("Mar&kdown Preview"), this, [this]() {
        m_markdownMode->cycle(currentEditor()); // Source -> Side by side -> Rendered
    });
    markdownPreviewAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_M));
    markdownPreviewAction->setToolTip(tr("Cycle Markdown view: source, side by side, rendered"));
    m_viewMenu->addAction(m_markdownMode->outlineAction());

    QAction *fullScreenAction = m_viewMenu->addAction(tr("&Full Screen"), this, &MainWindow::toggleFullScreen);
    fullScreenAction->setShortcut(QKeySequence::FullScreen);

    m_viewMenu->addSeparator();

    QAction *splitVertAction = m_viewMenu->addAction(tr("Split &Vertical"), this, &MainWindow::splitVertical);
    splitVertAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Backslash));

    QAction *splitHorizAction = m_viewMenu->addAction(tr("Split &Horizontal"), this, &MainWindow::splitHorizontal);
    splitHorizAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Backslash));

    m_viewMenu->addAction(tr("&Move to Other View"), this, &MainWindow::moveToOtherView);

    QAction *closeSplitAction = m_viewMenu->addAction(tr("Close S&plit"), this, &MainWindow::closeSplit);
    closeSplitAction->setShortcut(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_Backslash));

    QAction *focusOtherAction = m_viewMenu->addAction(tr("Focus &Other Split"), this, &MainWindow::focusOtherSplit);
    focusOtherAction->setShortcut(QKeySequence(Qt::Key_F6));
    setupSyncScrollActions();
}

namespace {

// One palette entry per action of menu, under category. With expandSubmenus,
// a submenu adds its own actions (one level) instead of itself.
void addMenuToPalette(CommandPalette *palette, const QMenu *menu, const QString &category,
                      bool expandSubmenus)
{
    for (QAction *action : menu->actions()) {
        if (action->isSeparator() || action->text().isEmpty()) continue;
        if (!expandSubmenus || !action->menu()) {
            palette->addAction(action, category);
            continue;
        }
        for (QAction *subAction : action->menu()->actions()) {
            if (!subAction->isSeparator() && !subAction->text().isEmpty())
                palette->addAction(subAction, category);
        }
    }
}

} // namespace

void MainWindow::populateCommandPalette()
{
    if (!m_commandPalette) return;

    m_commandPalette->clearActions();
    // Only the Edit menu's submenus are opened up (Line Operations, Convert Case, ...).
    addMenuToPalette(m_commandPalette, m_fileMenu, tr("File"), false);
    addMenuToPalette(m_commandPalette, m_editMenu, tr("Edit"), true);
    addMenuToPalette(m_commandPalette, m_searchMenu, tr("Search"), false);
    addMenuToPalette(m_commandPalette, m_viewMenu, tr("View"), false);
    addMenuToPalette(m_commandPalette, m_toolsMenu, tr("Tools"), false);
    addMenuToPalette(m_commandPalette, m_helpMenu, tr("Help"), false);
}

void MainWindow::openRecentFile()
{
    QAction *action = qobject_cast<QAction*>(sender());
    if (action) {
        openFile(action->data().toString());
    }
}

void MainWindow::clearRecentFiles()
{
    DocumentManager::instance().clearRecentFiles();
    updateRecentFilesMenu();
}

void MainWindow::updateRecentFilesMenu()
{
    m_recentFilesMenu->clear();

    const QStringList &recentFiles = DocumentManager::instance().recentFiles();
    for (const QString &file : recentFiles) {
        QAction *action = m_recentFilesMenu->addAction(FileUtils::fileName(file));
        action->setData(file);
        action->setToolTip(UntrustedText::toolTip(file));
        connect(action, &QAction::triggered, this, &MainWindow::openRecentFile);
    }

    if (!recentFiles.isEmpty()) {
        m_recentFilesMenu->addSeparator();
        m_recentFilesMenu->addAction(tr("Clear Recent Files"), this, &MainWindow::clearRecentFiles);
    }

    m_recentFilesMenu->setEnabled(!recentFiles.isEmpty());
}
