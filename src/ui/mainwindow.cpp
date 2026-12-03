#include "mainwindow.h"
#include "ui/untrustedtext.h"
#include "markdownmode.h"
#include "tabwidget.h"
#include "editor.h"
#include "theme.h"
#include "lspbridge.h"
#include "core/lspmanager.h"
#include "core/lspclient.h"
#include "core/llmevaluator.h"
#include "statusbar.h"
#include "searchdialog.h"
#include "searchresultspanel.h"
#include "incrementalsearchbar.h"
#include "core/searchengine.h"
#include "preferencesdialog.h"
#include "commandpalette.h"
#include "terminalwidget.h"
#include "toolbarmanager.h"
#include "notificationbar.h"
#include "documentmap.h"
#include "functionlist.h"
#include "macrodialog.h"
#include "evalresultwidget.h"
#include "endpointconfigdialog.h"
#include "gitcommitdialog.h"
#include "plugindialog.h"
#include "themeeditor.h"
#include "core/document.h"
#include "core/textbuffer.h"
#include "core/documentmanager.h"
#include "core/session.h"
#include "core/macrorecorder.h"
#include "core/pluginmanager.h"
#include "core/remoteconnection.h"
#include "remoteconnectiondialog.h"
#include "utils/settings.h"
#include "utils/fileutils.h"
#include "syntax/languagemanager.h"

#include <QApplication>
#include <QFileDialog>
#include <QMessageBox>
#include <QInputDialog>
#include <QCloseEvent>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QUrl>
#include <QVBoxLayout>
#include <QTextDocument>
#include <QAction>
#include <QActionGroup>
#include <QShortcut>
#include <QIcon>
#include <QStyle>
#include <QPrinter>
#include <QPrintDialog>
#include <QPrintPreviewDialog>
#include <QPixmap>
#include <QPainter>
#include <QFileInfo>
#include <QPushButton>
#include <QDesktopServices>
#include <QStandardPaths>
#include <QDir>
#include <QLocale>
#include <QSettings>
#include <QClipboard>

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setupUi();
    setupMenus();
    setupFolderPane();  // after the menus: it adds its actions to File and View
    setupEncodingTools();
    setupToolBar();
    setupStatusBar();
    setupShortcuts();
    setupSessionAutosave();

    // Clipboard tracking for Paste action
    connect(QApplication::clipboard(), &QClipboard::dataChanged, this, &MainWindow::syncPasteActions);

    // Plugin system
    initPluginSystem();

    // Create initial empty document
    newFile();

    updateWindowTitle();
}

MainWindow::~MainWindow()
{
    PluginManager::instance().unloadAllPlugins();
    delete m_editorAPI;
    m_editorAPI = nullptr;
    // The editors die in ~QWidget, after this object is no longer a
    // MainWindow: their destroyed() must not reach the evaluation handler.
    disconnect(m_evalEditorClosed);
}

void MainWindow::setupUi()
{
    setWindowTitle("PrimeEdit");
    setWindowIcon(QIcon(":/icons/prime_edit_icon.png"));
    resize(1200, 800);
    setAcceptDrops(true);

    m_tabWidget = new TabWidget(this);

    // Wrap tab widget with incremental search bar
    QWidget *centralContainer = new QWidget(this);
    QVBoxLayout *centralLayout = new QVBoxLayout(centralContainer);
    centralLayout->setContentsMargins(0, 0, 0, 0);
    centralLayout->setSpacing(0);
    m_incrementalSearchBar = new IncrementalSearchBar(centralContainer);
    m_incrementalSearchBar->hide();
    m_notificationBar = new NotificationBar(centralContainer);
    centralLayout->addWidget(m_incrementalSearchBar);
    centralLayout->addWidget(m_notificationBar);

    // Use a QSplitter to hold tab widgets for split view
    m_splitter = new QSplitter(Qt::Horizontal, centralContainer);
    m_splitter->addWidget(m_tabWidget);
    centralLayout->addWidget(m_splitter);
    setCentralWidget(centralContainer);

    connectTabWidget(m_tabWidget);

    // Track last-focused tab widget so activeTabWidget() works during menus/dialogs
    connect(qApp, &QApplication::focusChanged, this, [this](QWidget*, QWidget *now) {
        if (!now) return;
        QWidget *w = now;
        while (w) {
            if (w == m_tabWidget) { m_lastActiveTabWidget = m_tabWidget; return; }
            if (w == m_tabWidget2) { m_lastActiveTabWidget = m_tabWidget2; return; }
            w = w->parentWidget();
        }
    });

    connect(m_incrementalSearchBar, &IncrementalSearchBar::searchChanged,
            this, &MainWindow::onIncrementalSearchChanged);
    connect(m_incrementalSearchBar, &IncrementalSearchBar::findNext, this, [this]() { incrementalFind(false); });
    connect(m_incrementalSearchBar, &IncrementalSearchBar::findPrevious, this, [this]() { incrementalFind(true); });

    // Setup search results dock widget
    m_searchResultsPanel = new SearchResultsPanel(this);
    m_searchResultsDock = new QDockWidget(tr("Search Results"), this);
    m_searchResultsDock->setWidget(m_searchResultsPanel);
    m_searchResultsDock->setAllowedAreas(Qt::BottomDockWidgetArea);
    addDockWidget(Qt::BottomDockWidgetArea, m_searchResultsDock);
    m_searchResultsDock->hide();
    connectSearchResults();

    // Setup terminal dock widget
    m_terminal = new TerminalWidget(this);
    m_terminalDock = new QDockWidget(tr("Terminal"), this);
    m_terminalDock->setWidget(m_terminal);
    m_terminalDock->setAllowedAreas(Qt::BottomDockWidgetArea | Qt::TopDockWidgetArea);
    addDockWidget(Qt::BottomDockWidgetArea, m_terminalDock);
    m_terminalDock->hide();  // Hidden by default

    // Setup document map dock widget
    m_documentMap = new DocumentMapWidget(this);
    m_documentMapDock = new QDockWidget(tr("Document Map"), this);
    m_documentMapDock->setWidget(m_documentMap);
    m_documentMapDock->setAllowedAreas(Qt::RightDockWidgetArea);
    addDockWidget(Qt::RightDockWidgetArea, m_documentMapDock);
    m_documentMapDock->hide();

    // Setup function list dock widget
    m_functionList = new FunctionListPanel(this);
    m_functionListDock = new QDockWidget(tr("Function List"), this);
    m_functionListDock->setWidget(m_functionList);
    m_functionListDock->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);
    addDockWidget(Qt::RightDockWidgetArea, m_functionListDock);
    m_functionListDock->hide();

    m_markdownMode = new MarkdownModeController(this);
    connect(m_markdownMode, &MarkdownModeController::openFileRequested,
            this, [this](const QString &path) { openFile(path); });

    connect(m_functionList, &FunctionListPanel::functionActivated, this, [this](int line) {
        Editor *e = currentEditor();
        if (e) e->goToLine(line);
    });

    // File change monitoring
    // File change monitoring (D8): the reload bar never reloads silently
    connect(&DocumentManager::instance(), &DocumentManager::fileExternallyModified,
            this, &MainWindow::onFileExternallyModified);
    connect(m_notificationBar, &NotificationBar::accepted, this, &MainWindow::onReloadAccepted);
    connect(m_notificationBar, &NotificationBar::rejected, this, &MainWindow::onReloadRejected);

    // LSP Bridge
    m_lspBridge = new LSPBridge(this, this);

    // LLM Evaluator
    m_evaluator = new LLMEvaluator(this);
    connect(m_evaluator, &LLMEvaluator::resultReady,
            this, &MainWindow::onEvalResult);
    connect(m_evaluator, &LLMEvaluator::errorOccurred,
            this, [this](const QString &err) {
        if (m_evalResult) m_evalResult->hide();
        statusBar()->showMessage(tr("Evaluation error: %1").arg(err), 5000);
    });

    // Connect settings signals to apply changes globally
    connect(&Settings::instance(), &Settings::themeChanged, this, [this](const QString &themeName) {
        // applyTheme() already calls qApp->setStyleSheet() and emits themeChanged
        // Do NOT call setStyleSheet again — double application during signal processing crashes
        ThemeManager::instance().applyTheme(themeName);
    });

    connect(&Settings::instance(), &Settings::fontChanged, this, [this]() {
        // Re-apply theme to pick up font changes in stylesheets
        ThemeManager::instance().applyTheme(ThemeManager::instance().currentTheme());
    });

    // Settings reach the editors of both panes (allEditors), not only pane 1.
    connect(&Settings::instance(), &Settings::wordWrapChanged, this, [this](bool enabled) {
        for (Editor *e : allEditors()) e->setWordWrapEnabled(enabled);
    });

    connect(&Settings::instance(), &Settings::lineNumbersChanged, this, [this](bool enabled) {
        for (Editor *e : allEditors()) e->setLineNumbersVisible(enabled);
    });

    connect(&Settings::instance(), &Settings::highlightCurrentLineChanged, this, [this](bool) {
        // Re-setting an unchanged cursor emits no signal, so this has only ever
        // scrolled the caret into view; the highlight follows the next caret move.
        for (Editor *e : allEditors()) {
            e->ensureCaretVisible();
        }
    });
}

void MainWindow::setupMenus()
{
    // ============================================================
    // File menu
    // ============================================================
    m_fileMenu = menuBar()->addMenu(tr("&File"));

    m_newAction = m_fileMenu->addAction(tr("&New"), this, &MainWindow::newFile);
    m_newAction->setShortcut(QKeySequence::New);

    m_openAction = m_fileMenu->addAction(tr("&Open..."), this, [this]() { openFile(); });
    m_openAction->setShortcut(QKeySequence::Open);

    m_recentFilesMenu = m_fileMenu->addMenu(tr("Open &Recent"));
    updateRecentFilesMenu();

    QAction *openRemoteAction = m_fileMenu->addAction(
        tr("Open Re&mote..."), this, &MainWindow::openRemoteFile);
    openRemoteAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_O));

    m_fileMenu->addSeparator();

    m_saveAction = m_fileMenu->addAction(tr("&Save"), this, &MainWindow::saveFile);
    m_saveAction->setShortcut(QKeySequence::Save);

    m_saveAsAction = m_fileMenu->addAction(tr("Save &As..."), this, &MainWindow::saveFileAs);
    m_saveAsAction->setShortcut(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_S));

    m_saveAllAction = m_fileMenu->addAction(tr("Save A&ll"), this, &MainWindow::saveAllFiles);
    m_saveAllAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_S));

    QAction *reloadAction = m_fileMenu->addAction(tr("Reload from Disk"), this, &MainWindow::reloadFromDisk);
    reloadAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_R));

    m_fileMenu->addSeparator();

    m_closeAction = m_fileMenu->addAction(tr("&Close"), this, [this]() { closeFile(); });
    m_closeAction->setShortcut(QKeySequence::Close);

    QAction *closeAllAction = m_fileMenu->addAction(tr("Close All"), this, &MainWindow::closeAllFiles);
    setupCloseMultipleMenu();

    m_fileMenu->addSeparator();

    m_printAction = m_fileMenu->addAction(tr("&Print..."), this, &MainWindow::printFile);
    m_printAction->setShortcut(QKeySequence::Print);

    m_fileMenu->addSeparator();

    QAction *exitAction = m_fileMenu->addAction(tr("E&xit"), this, &QWidget::close);
    exitAction->setShortcut(QKeySequence::Quit);

    // ============================================================
    // Edit menu
    // ============================================================
    m_editMenu = menuBar()->addMenu(tr("&Edit"));

    m_undoAction = m_editMenu->addAction(tr("&Undo"), this, &MainWindow::undo);
    m_undoAction->setShortcut(QKeySequence::Undo);

    m_redoAction = m_editMenu->addAction(tr("&Redo"), this, &MainWindow::redo);
    m_redoAction->setShortcut(QKeySequence::Redo);

    m_editMenu->addSeparator();

    m_cutAction = m_editMenu->addAction(tr("Cu&t"), this, &MainWindow::cut);
    m_cutAction->setShortcut(QKeySequence::Cut);

    m_copyAction = m_editMenu->addAction(tr("&Copy"), this, &MainWindow::copy);
    m_copyAction->setShortcut(QKeySequence::Copy);

    m_pasteAction = m_editMenu->addAction(tr("&Paste"), this, &MainWindow::paste);
    m_pasteAction->setShortcut(QKeySequence::Paste);

    m_editMenu->addSeparator();

    QAction *selectAllAction = m_editMenu->addAction(tr("Select &All"), this, &MainWindow::selectAll);
    selectAllAction->setShortcut(QKeySequence::SelectAll);

    QAction *columnEditorAction = m_editMenu->addAction(tr("Column Editor..."), this, &MainWindow::columnEditor);
    columnEditorAction->setShortcut(QKeySequence(Qt::ALT | Qt::Key_C));
    m_editMenu->addAction(tr("Begin/End Select"), this, &MainWindow::beginEndSelect);  // menu only (Ctrl+Alt+B is taken)

    m_editMenu->addSeparator();

    // Line operations submenu
    QMenu *lineOpsMenu = m_editMenu->addMenu(tr("&Line Operations"));

    m_duplicateLineAction = lineOpsMenu->addAction(tr("&Duplicate Line"), this, &MainWindow::duplicateLine);
    m_duplicateLineAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_D));

    m_deleteLineAction = lineOpsMenu->addAction(tr("De&lete Line"), this, &MainWindow::deleteLine);
    m_deleteLineAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_K));

    QAction *moveLineUpAction = lineOpsMenu->addAction(tr("Move Line &Up"), this, &MainWindow::moveLineUp);
    moveLineUpAction->setShortcut(QKeySequence(Qt::ALT | Qt::Key_Up));

    QAction *moveLineDownAction = lineOpsMenu->addAction(tr("Move Line &Down"), this, &MainWindow::moveLineDown);
    moveLineDownAction->setShortcut(QKeySequence(Qt::ALT | Qt::Key_Down));

    setupLineOperationsMenu(lineOpsMenu);
    setupNppEditMenus();  // Convert Case, Blank Operations, EOL Conversion, ...

    m_editMenu->addSeparator();

    m_toggleCommentAction = m_editMenu->addAction(tr("Toggle &Comment"), this, &MainWindow::toggleComment);
    m_toggleCommentAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Slash));

    m_editMenu->addSeparator();

    QAction *preferencesAction = m_editMenu->addAction(tr("&Preferences..."), this, &MainWindow::showPreferences);
    preferencesAction->setShortcut(QKeySequence::Preferences);

    // ============================================================
    // Search menu
    // ============================================================
    m_searchMenu = menuBar()->addMenu(tr("&Search"));

    m_findAction = m_searchMenu->addAction(tr("&Find..."), this, &MainWindow::find);
    m_findAction->setShortcut(QKeySequence::Find);

    m_findNextAction = m_searchMenu->addAction(tr("Find &Next"), this, &MainWindow::findNext);
    m_findNextAction->setShortcut(QKeySequence::FindNext);

    m_findPrevAction = m_searchMenu->addAction(tr("Find &Previous"), this, &MainWindow::findPrevious);
    m_findPrevAction->setShortcut(QKeySequence::FindPrevious);

    m_replaceAction = m_searchMenu->addAction(tr("&Replace..."), this, &MainWindow::replace);
    m_replaceAction->setShortcut(QKeySequence::Replace);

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
    m_toggleBookmarkAction = m_searchMenu->addAction(tr("Toggle &Bookmark"), this, &MainWindow::toggleBookmark);
    m_toggleBookmarkAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_F2));

    m_nextBookmarkAction = m_searchMenu->addAction(tr("&Next Bookmark"), this, &MainWindow::nextBookmark);
    m_nextBookmarkAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_F2));

    m_prevBookmarkAction = m_searchMenu->addAction(tr("&Previous Bookmark"), this, &MainWindow::previousBookmark);
    m_prevBookmarkAction->setShortcut(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_F2));

    m_clearBookmarksAction = m_searchMenu->addAction(tr("Clear All Book&marks"), this, &MainWindow::clearAllBookmarks);
    setupNppSearchMenu();  // Select and Find, braces, bookmarked-line operations

    // ============================================================
    // View menu
    // ============================================================
    m_viewMenu = menuBar()->addMenu(tr("&View"));

    m_wordWrapAction = m_viewMenu->addAction(tr("&Word Wrap"));
    m_wordWrapAction->setCheckable(true);
    m_wordWrapAction->setChecked(Settings::instance().wordWrap());
    connect(m_wordWrapAction, &QAction::toggled, this, &MainWindow::toggleWordWrap);

    QAction *lineNumbersAction = m_viewMenu->addAction(tr("&Line Numbers"));
    lineNumbersAction->setCheckable(true);
    lineNumbersAction->setChecked(Settings::instance().showLineNumbers());
    connect(lineNumbersAction, &QAction::toggled, this, &MainWindow::toggleLineNumbers);

    QAction *terminalAction = m_viewMenu->addAction(tr("&Terminal"));
    terminalAction->setCheckable(true);
    terminalAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Apostrophe));
    connect(terminalAction, &QAction::toggled, this, &MainWindow::toggleTerminal);

    m_viewMenu->addSeparator();

    m_zoomInAction = m_viewMenu->addAction(tr("Zoom &In"), this, &MainWindow::zoomIn);
    m_zoomInAction->setShortcut(QKeySequence::ZoomIn);

    m_zoomOutAction = m_viewMenu->addAction(tr("Zoom &Out"), this, &MainWindow::zoomOut);
    m_zoomOutAction->setShortcut(QKeySequence::ZoomOut);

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

    // ============================================================
    // Encoding menu
    // ============================================================
    m_encodingMenu = menuBar()->addMenu(tr("&Encoding"));
    QActionGroup *encGroup = new QActionGroup(this);

    QAction *encUtf8 = m_encodingMenu->addAction(tr("Encode in UTF-8"), this, &MainWindow::convertToUTF8);
    encUtf8->setData(QStringLiteral("UTF-8"));
    encGroup->addAction(encUtf8);

    QAction *encUtf8Bom = m_encodingMenu->addAction(tr("Encode in UTF-8-BOM"), this, &MainWindow::convertToUTF8BOM);
    encUtf8Bom->setData(QStringLiteral("UTF-8-BOM"));
    encGroup->addAction(encUtf8Bom);

    QAction *encAnsi = m_encodingMenu->addAction(tr("Encode in ANSI"), this, &MainWindow::convertToANSI);
    encAnsi->setData(QStringLiteral("ISO-8859-1"));
    encGroup->addAction(encAnsi);

    QAction *encUcs2Be = m_encodingMenu->addAction(tr("Encode in UCS-2 BE BOM"), this, &MainWindow::convertToUCS2BE);
    encUcs2Be->setData(QStringLiteral("UTF-16BE-BOM"));
    encGroup->addAction(encUcs2Be);

    QAction *encUcs2Le = m_encodingMenu->addAction(tr("Encode in UCS-2 LE BOM"), this, &MainWindow::convertToUCS2LE);
    encUcs2Le->setData(QStringLiteral("UTF-16LE-BOM"));
    encGroup->addAction(encUcs2Le);

    // ============================================================
    // Language menu
    // ============================================================
    m_languageMenu = menuBar()->addMenu(tr("&Language"));
    m_languageMenu->setStyleSheet("QMenu { max-height: 600px; }");
    QAction *autoDetect = m_languageMenu->addAction(tr("Auto-detect"));
    connect(autoDetect, &QAction::triggered, this, [this]() {
        Editor *e = currentEditor();
        if (!e || !e->document()) return;
        QString detected = LanguageManager::instance().detectLanguage(
            e->document()->filePath(), e->toPlainText());
        e->setLanguage(detected);
    });
    m_languageMenu->addSeparator();

    // Group languages into categorized submenus to avoid one massive list
    QStringList langs = LanguageManager::instance().availableLanguages();
    std::sort(langs.begin(), langs.end());

    // Split into alphabetical submenus
    QMap<QChar, QMenu*> letterMenus;
    for (const QString &lang : langs) {
        QChar letter = lang.at(0).toUpper();
        if (!letterMenus.contains(letter)) {
            QString label = QString("%1...").arg(letter);
            letterMenus[letter] = m_languageMenu->addMenu(label);
        }
        QAction *a = letterMenus[letter]->addAction(lang);
        connect(a, &QAction::triggered, this, [this, lang]() {
            Editor *e = currentEditor();
            if (e) e->setLanguage(lang);
        });
    }

    // ============================================================
    // Settings menu
    // ============================================================
    m_settingsMenu = menuBar()->addMenu(tr("&Settings"));
    m_settingsMenu->addAction(tr("&Preferences..."), this, &MainWindow::showPreferences);
    m_settingsMenu->addAction(tr("&Style Configurator..."), this, &MainWindow::showStyleConfigurator);
    // Not built yet: hidden for 1.1.0 rather than shown permanently disabled.
    m_settingsMenu->addAction(tr("&Shortcut Mapper..."))->setVisible(false);

    // ============================================================
    // Tools menu (Command Palette only)
    // ============================================================
    m_toolsMenu = menuBar()->addMenu(tr("&Tools"));

    QAction *commandPaletteAction = m_toolsMenu->addAction(tr("Command &Palette..."), this, &MainWindow::showCommandPalette);
    commandPaletteAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_P));

    m_toolsMenu->addSeparator();
    QAction *evalAction = m_toolsMenu->addAction(
        tr("&Evaluate Selection"), this, &MainWindow::evaluateSelection);
    evalAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_E));
    m_toolsMenu->addAction(
        tr("Configure &Endpoint..."), this, &MainWindow::configureEndpoint);
    m_toolsMenu->addSeparator();
    m_toolsMenu->addAction(
        tr("&Plugins..."), this, &MainWindow::showPluginDialog);
    setupNppToolsMenu();  // MD5/SHA, MIME Tools, Converter

    // ============================================================
    // Macro menu
    // ============================================================
    m_macroMenu = menuBar()->addMenu(tr("&Macro"));
    m_startRecordingAction = m_macroMenu->addAction(tr("Start &Recording"), this, &MainWindow::startRecordingMacro, QKeySequence(Qt::Key_F9));
    m_stopRecordingAction = m_macroMenu->addAction(tr("&Stop Recording"), this, &MainWindow::stopRecordingMacro, QKeySequence(Qt::SHIFT | Qt::Key_F9));
    m_playbackAction = m_macroMenu->addAction(tr("&Playback"), this, &MainWindow::playbackMacro, QKeySequence(Qt::Key_F10));
    m_macroMenu->addAction(tr("Run &Multiple Times..."), this, &MainWindow::runMacroMultipleTimes);
    m_macroMenu->addSeparator();
    m_macroMenu->addAction(tr("Save Macro..."), this, &MainWindow::saveMacro);
    m_macroMenu->addAction(tr("Load Macro..."), this, &MainWindow::loadMacro);

    // ============================================================
    // Run menu
    // ============================================================
    m_runMenu = menuBar()->addMenu(tr("&Run"));
    m_runMenu->addAction(tr("&Launch in Terminal"), this, &MainWindow::launchInTerminal);
    m_runMenu->addAction(tr("Open Containing &Folder"), this, qOverload<>(&MainWindow::openContainingFolder));

    // ============================================================
    // Git menu
    // ============================================================
    m_gitMenu = menuBar()->addMenu(tr("&Git"));

    QAction *gitCommitAction = m_gitMenu->addAction(
        tr("&Commit..."), this, &MainWindow::gitCommit);
    gitCommitAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_G));

    m_gitMenu->addAction(
        tr("Switch &Branch..."), this, &MainWindow::gitBranchSwitch);

    m_gitMenu->addSeparator();
    m_gitMenu->addAction(tr("&Refresh Branch"), this, &MainWindow::updateGitBranch);

    // ============================================================
    // Plugins menu
    // ============================================================
    QMenu *pluginsMenu = menuBar()->addMenu(tr("&Plugins"));

    QStringList pluginNames = PluginManager::instance().pluginNames();
    if (pluginNames.isEmpty()) {
        pluginsMenu->addAction(tr("(No plugins loaded)"))->setEnabled(false);
    } else {
        for (const QString &name : pluginNames) {
            QAction *action = pluginsMenu->addAction(name);
            action->setCheckable(true);
            action->setChecked(true);
        }
    }

    pluginsMenu->addSeparator();
    pluginsMenu->addAction(tr("Open Plugin &Directory..."), this, [this]() {
        QString dir = QStandardPaths::writableLocation(
            QStandardPaths::AppConfigLocation) + "/plugins";
        QDir().mkpath(dir);
        QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
    });

    // ============================================================
    // Window menu (dynamically populated)
    // ============================================================
    setupWindowMenu();

    // ============================================================
    // ? (Help) menu
    // ============================================================
    m_helpMenu = menuBar()->addMenu(tr("?"));

    m_helpMenu->addAction(tr("&About PrimeEdit"), this, &MainWindow::showAbout);
    m_helpMenu->addAction(tr("About &Qt"), qApp, &QApplication::aboutQt);
}

void MainWindow::setupToolBar()
{
    ToolbarManager *toolbarMgr = new ToolbarManager(this, this);
    toolbarMgr->createToolbars();
    m_mainToolBar = toolbarMgr->toolbar();
    m_toolbarPasteAction = toolbarMgr->action(QStringLiteral("paste"));
}

// Edit > Paste and the toolbar's Paste follow Editor::canPaste (B13).
void MainWindow::syncPasteActions()
{
    Editor *editor = currentEditor();
    const bool canPaste = editor && editor->canPaste();
    if (m_pasteAction) m_pasteAction->setEnabled(canPaste);
    if (m_toolbarPasteAction) m_toolbarPasteAction->setEnabled(canPaste);
}

void MainWindow::setupStatusBar()
{
    m_statusBar = new StatusBarWidget(this);
    setStatusBar(m_statusBar);

    // Git branch indicator in status bar
    m_gitBranchLabel = UntrustedText::plainLabel(QString(), this);  // a branch name may hold "<"
    m_gitBranchLabel->setStyleSheet(
        "QLabel { padding: 0 8px; color: #999; }");
    m_statusBar->addPermanentWidget(m_gitBranchLabel);
    updateGitBranch();
}

void MainWindow::setupShortcuts()
{
    // Go to Definition (F12)
    QShortcut *gotoDefShortcut = new QShortcut(QKeySequence(Qt::Key_F12), this);
    connect(gotoDefShortcut, &QShortcut::activated,
            this, &MainWindow::gotoDefinition);

    // Find References (Shift+F12)
    QShortcut *refsShortcut = new QShortcut(
        QKeySequence(Qt::SHIFT | Qt::Key_F12), this);
    connect(refsShortcut, &QShortcut::activated,
            this, &MainWindow::findReferences);

    // Rename Symbol (F2)
    QShortcut *renameShortcut = new QShortcut(QKeySequence(Qt::Key_F2), this);
    connect(renameShortcut, &QShortcut::activated,
            this, &MainWindow::renameSymbol);

    // Go to Line (Ctrl+G)
    QShortcut *goToLineShortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_G), this);
    connect(goToLineShortcut, &QShortcut::activated, this, &MainWindow::goToLineDialog);

    // Tab navigation
    QShortcut *nextTabShortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_PageDown), this);
    connect(nextTabShortcut, &QShortcut::activated, this, &MainWindow::nextTab);

    QShortcut *prevTabShortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_PageUp), this);
    connect(prevTabShortcut, &QShortcut::activated, this, &MainWindow::previousTab);

    // Distraction-free mode
    QShortcut *distractionFreeShortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_F11), this);
    connect(distractionFreeShortcut, &QShortcut::activated, this, &MainWindow::toggleDistractionFree);
}

// File > New: in the active view, as Notepad++ does.
void MainWindow::newFile()
{
    newUntitledFile(QString(), activeTabWidget());
}

QList<Editor*> MainWindow::allEditors() const
{
    QList<Editor*> editors;
    for (TabWidget *tw : {m_tabWidget, m_tabWidget2}) {
        if (!tw) continue;
        for (int i = 0; i < tw->count(); ++i) {
            if (Editor *ed = qobject_cast<Editor*>(tw->widget(i))) {
                editors.append(ed);
            }
        }
    }
    return editors;
}

void MainWindow::showNotification(const QString &message)
{
    m_notificationBar->showInfo(message);
}

void MainWindow::showNotificationWhenFree(const QString &message)
{
    m_notificationBar->showInfoWhenFree(message);
}

// Brings an editor already showing path to the front in whichever pane holds it,
// so opening a file twice never creates a second editor for it.
Editor *MainWindow::activateOpenEditor(const QString &path)
{
    for (TabWidget *tw : {m_tabWidget, m_tabWidget2}) {
        if (!tw) continue;
        for (int i = 0; i < tw->count(); ++i) {
            Editor *ed = qobject_cast<Editor*>(tw->widget(i));
            if (ed && ed->document() && ed->document()->filePath() == path) {
                tw->setCurrentIndex(i);
                tw->currentWidget()->setFocus();
                pinPreviewTab(ed);  // any route but a folder-pane click pins (§3.3)
                return ed;
            }
        }
    }
    return nullptr;
}

// B4: file name, extension, then shebang, as Language > Auto-detect does
// (without its content guesses). Reads only the first line's bytes.
QString detectedLanguage(Document *doc, const QString &path)
{
    QString firstLine;
    if (TextBuffer *buffer = doc->buffer()) {
        const qint64 length = qMin<qint64>(buffer->length(), 256);
        firstLine = QString::fromUtf8(buffer->rangePointer(0, length), int(length)).section('\n', 0, 0);
    }
    return LanguageManager::instance().languageForFile(path, firstLine);
}

Editor *MainWindow::openFile(const QString &filePath)
{
    QString path = filePath;
    if (path.isEmpty()) {
        path = QFileDialog::getOpenFileName(this, tr("Open File"), QString(),
                                            FileUtils::combinedFilter());
    }

    if (path.isEmpty()) {
        return nullptr;
    }
    QString error;
    Editor *editor = openFileQuietly(path, &error);
    if (!editor) {
        QMessageBox::warning(this, tr("Error"), UntrustedText::richText(error));
    }
    return editor;
}

Editor *MainWindow::openFileQuietly(const QString &path, QString *error, TabWidget *pane,
                                    RecentFilesPolicy recent)
{
    // C1 (folder pane spec): a folder never reaches DocumentManager, whatever
    // the route (recent files, plugins, Go to Definition).
    if (QFileInfo(path).isDir()) {
        *error = tr("%1 is a folder").arg(path);
        return nullptr;
    }
    if (Editor *existing = activateOpenEditor(path)) {
        return existing;
    }
    TabWidget *tw = pane ? pane : activeTabWidget();

    QApplication::setOverrideCursor(Qt::WaitCursor);  // spec 3.10: a large view loads for seconds
    Document *doc = DocumentManager::instance().openDocument(path, recent);
    QApplication::restoreOverrideCursor();
    if (!doc) {
        const QString reason = DocumentManager::instance().lastOpenError();
        *error = reason.isEmpty() ? tr("Could not open file: %1").arg(path)
                                  : tr("Could not open file: %1\n%2").arg(path, reason);
        return nullptr;
    }

    doc->setLanguage(detectedLanguage(doc, path));

    // Taken before the new tab exists; closed once the file's tab is current.
    QPointer<Editor> pristine = solePristineUntitled();
    Editor *editor = createEditor(doc);
    int index = tw->addTab(editor, doc->displayName());
    tw->setTabIcon(index, TabBar::iconForFile(path));
    tw->setCurrentIndex(index);
    focusCurrentEditorIn(tw);
    if (pristine && isPristineUntitled(pristine))  // only without a second view: in pane 1
        closeTab(m_tabWidget, m_tabWidget->indexOf(pristine));
    showOpenNotices(doc);

    if (m_lspBridge) m_lspBridge->onEditorOpened(editor);

    PluginManager::instance().broadcastFileOpened(path);

    updateWindowTitle();
    return editor;
}

void MainWindow::saveFile()
{
    saveEditor(currentEditor());
}

void MainWindow::saveFileAs()
{
    saveEditorAs(currentEditor());
}

void MainWindow::saveAllFiles()
{
    // Each save names its editor, so no tab is activated or focused on the way.
    // Read-only and partial-view documents cannot be saved and are skipped.
    for (Editor *editor : allEditors()) {
        Document *doc = editor->document();
        if (doc && doc->isModified() && !doc->isReadOnly() && !doc->isPartialView()) {
            saveEditor(editor);
        }
    }
}

// Saves this editor's document, whichever pane holds it and whatever has focus.
// Returns true only when the file was written (SaveResult::Ok).
bool MainWindow::saveEditor(Editor *editor)
{
    if (!editor || !editor->document()) {
        return false;
    }
    Document *doc = editor->document();
    if (doc->isUntitled()) {
        return saveEditorAs(editor);
    }
    editor->syncToDocument();
    if (!writeDocument(editor, doc->filePath())) {
        return false;
    }
    finishEditorSave(editor);
    const QString localPath = doc->filePath();
    if (m_remoteFiles.contains(localPath)) {
        uploadRemoteFile(localPath);  // auto-upload a remote file's local copy
    }
    return true;
}

bool MainWindow::saveEditorAs(Editor *editor)
{
    if (!editor || !editor->document()) {
        return false;
    }
    Document *doc = editor->document();
    if (doc->isPartialView()) {
        reportSaveFailure(doc, SaveResult::PartialView);
        return false;
    }
    // A restored draft whose original could not be reopened keeps that path
    const QString suggested = doc->isUntitled() ? doc->property("originalFilePath").toString()
                                                : doc->filePath();
    const QString path = QFileDialog::getSaveFileName(this, tr("Save File As"), suggested,
                                                      FileUtils::combinedFilter());
    if (path.isEmpty()) {
        return false;
    }
    editor->syncToDocument();
    if (!writeDocument(editor, path)) {
        return false;
    }
    // The name may have changed, so detect the language again
    doc->setLanguage(detectedLanguage(doc, path));
    finishEditorSave(editor);
    return true;
}

// Writes doc to path and reports any failure. "Save directly" is offered only
// when the Document says a direct write is safe (the folder refused the temp
// file); after ENOSPC or another error it would truncate the original.
bool MainWindow::writeDocument(Editor *editor, const QString &path)
{
    Document *doc = editor->document();
    noteMixedLineEndings(doc);
    SaveResult result = doc->saveAs(path);
    if (result == SaveResult::IoError && doc->directWriteAvailable()) {
        if (!confirmDirectWrite(doc)) {
            return false;  // the user cancelled; the file is untouched
        }
        result = doc->saveAs(path, WriteMode::AllowDirect);
    }
    if (result == SaveResult::EncodeLossy) {
        return resolveEncodeLossy(editor, path);
    }
    if (result != SaveResult::Ok) {
        reportSaveFailure(doc, result);
        return false;
    }
    return true;
}

// Both modified flags are cleared here, and only after SaveResult::Ok.
void MainWindow::finishEditorSave(Editor *editor)
{
    Document *doc = editor->document();
    editor->runSyncedEdit(SyncTarget::Clean, {});
    pinPreviewTab(editor);  // a save leaves `modified` clean, so it pins here (§3.3)
    if (doc->lastSaveWasDirect()) {
        showNotification(tr("'%1' was written in place, not atomically, to keep its hard link, "
                            "owner, group or permissions.").arg(doc->displayName()));
    }
    PluginManager::instance().broadcastFileSaved(doc->filePath());
    if (m_lspBridge) m_lspBridge->onEditorSaved(editor);
    updateWindowTitle();
    updateTabTextForDocument(doc);
    updateMenuState();
}

bool MainWindow::confirmDirectWrite(Document *doc)
{
    QMessageBox box(QMessageBox::Warning, tr("Save Failed"),
                    tr("'%1' could not be saved safely: %2\n\n"
                       "The folder does not allow a temporary file, so the file cannot be "
                       "replaced atomically. Saving directly writes over the file in place; "
                       "if the write is interrupted, the file can be left incomplete.")
                        .arg(doc->displayName(), doc->lastError()),
                    QMessageBox::Cancel, this);
    box.setTextFormat(Qt::PlainText);  // names the file (ui/untrustedtext.h)
    QPushButton *direct = box.addButton(tr("Save Directly (Not Atomic)"), QMessageBox::AcceptRole);
    box.setDefaultButton(QMessageBox::Cancel);
    box.exec();
    return box.clickedButton() == direct;
}

// A Restored file is byte-identical to the original, so it is "unchanged" too.
// Only a Damaged file, whose restore also failed, gets a different sentence.
QString MainWindow::saveFailureMessage(const SaveFailureInfo &info)
{
    if (info.diskState != Document::DiskState::Damaged) {
        return tr("Could not save '%1': %2\nThe file on disk is unchanged.")
            .arg(info.displayName, info.error);
    }
    if (info.recoveryPath.isEmpty()) {
        return tr("Could not save '%1': %2\nThe write failed part-way and '%1' may be "
                  "incomplete.").arg(info.displayName, info.error);
    }
    return tr("Could not save '%1': %2\nThe write failed part-way and '%1' may be incomplete. "
              "Its previous contents were saved to %3.")
        .arg(info.displayName, info.error, info.recoveryPath);
}

// Tells the user why the save failed and what it left on disk. Every result
// but Ok leaves both modified flags set, so the close prompt and the cache
// still see the edits.
void MainWindow::reportSaveFailure(Document *doc, SaveResult result)
{
    const QString name = doc->displayName();
    switch (result) {
    case SaveResult::PartialView:
        showNotification(tr("%1, so it cannot be saved. The file on disk is unchanged.")
                             .arg(partialViewReason(doc)));
        break;
    case SaveResult::ReadOnly:
        showNotification(tr("'%1' is read-only, so it cannot be saved. "
                            "The file on disk is unchanged.").arg(name));
        break;
    case SaveResult::EncodeLossy:
    case SaveResult::IoError:
        QMessageBox::warning(this, tr("Save Failed"),
                             UntrustedText::richText(saveFailureMessage({name, doc->lastSaveDiskState(),
                                                 doc->recoveryCopyPath(), doc->lastError()})));
        break;
    case SaveResult::Ok:
        break;
    }
}

void MainWindow::reloadFromDisk()
{
    Editor *editor = currentEditor();
    if (!editor || !editor->document() || editor->document()->isUntitled()) {
        return;
    }
    if (editor->document()->isModified()
        && QMessageBox::question(this, tr("Reload"),
                                 UntrustedText::richText(
                                     tr("Reload '%1' from disk? Your unsaved changes will be lost.")
                                         .arg(editor->document()->displayName())),
                                 QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
        return;
    }
    reloadEditor(editor);
}

bool MainWindow::closeFile(int index)
{
    TabWidget *tw = activeTabWidget();
    return closeTab(tw, index < 0 ? tw->currentIndex() : index);
}

// True when an editor other than this one, in either pane, shows its Document.
bool MainWindow::isDocumentShownElsewhere(const Editor *editor) const
{
    const Document *doc = editor->document();
    if (!doc) return false;
    for (const Editor *other : allEditors()) {
        if (other != editor && other->document() == doc) return true;
    }
    return false;
}

// Asks what to do with a modified document before its last editor closes. The
// prompt keys on isModified() alone, so read-only documents are asked too.
// Returns false when the user cancels or the save does not complete.
bool MainWindow::confirmCloseEditor(Editor *editor)
{
    Document *doc = editor->document();
    if (!doc || !doc->isModified()) {
        return true;
    }
    if (doc->isReadOnly() || doc->isPartialView()) {
        // Save would be refused, so offer only Discard or Cancel.
        return QMessageBox::question(
                   this, tr("Unsaved Changes"),
                   UntrustedText::richText(
                       tr("'%1' is read-only, so its changes cannot be saved. Discard them?")
                           .arg(doc->displayName())),
                   QMessageBox::Discard | QMessageBox::Cancel) == QMessageBox::Discard;
    }
    const QMessageBox::StandardButton result = QMessageBox::question(
        this, tr("Save Changes"),
        UntrustedText::richText(tr("Do you want to save changes to '%1'?").arg(doc->displayName())),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    if (result == QMessageBox::Cancel) {
        return false;
    }
    // Save this editor, not whichever one has focus
    return result == QMessageBox::Discard || saveEditor(editor);
}

// Closes the tab at index in the given pane. The pane is passed explicitly so a
// close request acts on the tab bar that sent it, never on the focused pane.
bool MainWindow::closeTab(TabWidget *tw, int index)
{
    if (!tw || index < 0 || index >= tw->count()) {
        return false;
    }
    Editor *editor = qobject_cast<Editor*>(tw->widget(index));
    if (!editor) {
        return false;
    }

    // Lifetime guard: while another editor shows this Document it stays open,
    // so closing one view never frees a Document the other pane still uses.
    const bool shared = isDocumentShownElsewhere(editor);
    if (!shared && !confirmCloseEditor(editor)) {
        return false;
    }
    Document *doc = shared ? nullptr : editor->document();
    const QString closedPath = doc ? doc->filePath() : QString();

    if (doc && m_lspBridge) {
        m_lspBridge->onEditorClosed(editor);  // the document's last view
    }
    tw->removeTab(index);
    editor->deleteLater();
    if (doc) {
        DocumentManager::instance().closeDocument(doc, true);
    }
    if (!closedPath.isEmpty()) {
        m_pendingReloads.remove(closedPath);
        PluginManager::instance().broadcastFileClosed(closedPath);
        releaseRemoteFile(closedPath);  // a remote file's local copy
    }

    if (tw == m_tabWidget2) {
        checkUnsplitNeeded();  // auto-unsplit when pane 2 is now empty
    }
    // Keep one empty tab in pane 1, unless every tab is being closed to exit
    if (m_tabWidget->count() == 0 && !m_closingAll) {
        newUntitledFile();
    }
    updateWindowTitle();
    return true;
}

bool MainWindow::closeAllFiles()
{
    // Prevent closeTab from creating a new tab after each close; one is
    // created at the end instead.
    m_closingAll = true;

    // Close pane 2 first (it unsplits when empty), then pane 1. Each close names
    // its pane, so the result never depends on which pane has focus.
    while (m_tabWidget2 && m_tabWidget2->count() > 0) {
        if (!closeTab(m_tabWidget2, 0)) {
            m_closingAll = false;
            return false;
        }
    }

    while (m_tabWidget->count() > 0) {
        if (!closeTab(m_tabWidget, 0)) {
            m_closingAll = false;
            return false;
        }
    }
    m_closingAll = false;
    newUntitledFile();  // one empty tab, as closing the last tab leaves (B7, Notepad++)
    return true;
}

void MainWindow::goToLine(int line)
{
    Editor *editor = currentEditor();
    if (editor) {
        editor->goToLine(line);
    }
}

int MainWindow::currentTabIndex() const
{
    return m_tabWidget->currentIndex();
}

void MainWindow::setCurrentTabIndex(int index)
{
    if (index >= 0 && index < m_tabWidget->count()) {
        m_tabWidget->setCurrentIndex(index);
    }
}

Editor *MainWindow::currentEditor() const
{
    return qobject_cast<Editor*>(activeTabWidget()->currentWidget());
}

int MainWindow::s_sessionAutosaveIntervalMs = 5000;

void MainWindow::setupSessionAutosave()
{
    m_sessionAutosaveTimer = new QTimer(this);
    m_sessionAutosaveTimer->setInterval(s_sessionAutosaveIntervalMs);
    connect(m_sessionAutosaveTimer, &QTimer::timeout, this, [this]() {
        Session::instance().save(this);
    });

    // Unsaved-document backup (crash safety net): a crash loses at most 30 s
    // of typing. Not started here, so no draft write runs inside a startup
    // modal before restore has finished (spec P1.11 3.3.1).
    m_draftBackupTimer = new QTimer(this);
    m_draftBackupTimer->setObjectName(QStringLiteral("draftBackupTimer"));
    m_draftBackupTimer->setInterval(30000);
    connect(m_draftBackupTimer, &QTimer::timeout, this, &MainWindow::backupDrafts);
}

// Only the first failure after a success notifies, so a full disk does not
// re-post the same message every 30 s (spec P1.11 3.2.3).
void MainWindow::backupDrafts()
{
    const bool stored = Session::instance().saveUnsavedDocuments(this);
    if (!stored && !m_draftCacheFailing) {
        showNotification(tr("Unsaved changes could not be stored for recovery. "
                            "Free disk space or save your files."));
    }
    m_draftCacheFailing = !stored;
}

// Enabling rebases the corrupt-file hold on the window as restore left it, so
// startup itself is never read as a user change.
void MainWindow::setSessionAutosaveEnabled(bool enabled)
{
    if (!enabled) {
        m_sessionAutosaveTimer->stop();
        m_draftBackupTimer->stop();
        return;
    }
    Session::instance().rebaseHold(this);
    m_sessionAutosaveTimer->start();
    m_draftBackupTimer->start();
}

bool MainWindow::sessionAutosaveActive() const
{
    return m_sessionAutosaveTimer->isActive();
}

void MainWindow::setSessionAutosaveIntervalForTest(int ms)
{
    s_sessionAutosaveIntervalMs = ms;
}

// Asked only when unsaved changes could not be stored at quit. Cancel is the
// default and the Escape answer, so an accidental key press keeps the window.
bool MainWindow::confirmQuitWithoutDrafts()
{
    QMessageBox box(QMessageBox::Warning, tr("Unsaved changes could not be kept"),
                    tr("Unsaved changes could not be kept"), QMessageBox::Cancel, this);
    box.setInformativeText(tr("PrimeEdit could not store your unsaved changes for recovery "
                              "(the disk may be full or the settings folder unwritable). "
                              "If you quit now, changes not yet stored for recovery are lost."));
    QPushButton *quit = box.addButton(tr("Quit and Discard Changes"),
                                      QMessageBox::DestructiveRole);
    box.setDefaultButton(QMessageBox::Cancel);
    box.setEscapeButton(QMessageBox::Cancel);
    box.exec();
    return box.clickedButton() == quit;
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    // Cancel below restarts exactly the timers that were running (R1-8).
    const bool sessionTimerWasActive = m_sessionAutosaveTimer->isActive();
    const bool draftTimerWasActive = m_draftBackupTimer->isActive();
    m_sessionAutosaveTimer->stop();  // no tick while editors are torn down
    m_draftBackupTimer->stop();
    // Notepad++ behavior: silently persist ALL unsaved documents. Quit asks
    // only when they could not be stored (spec P1.11 3.2.2). Remote files the
    // host does not have yet are settled after that (uploaded or kept).
    const bool draftsStored = Session::instance().saveUnsavedDocuments(this)
                              || confirmQuitWithoutDrafts();
    if (!draftsStored || !settleRemoteFilesBeforeQuit()) {
        event->ignore();
        if (sessionTimerWasActive) m_sessionAutosaveTimer->start();
        if (draftTimerWasActive) m_draftBackupTimer->start();
        return;
    }
    Session::instance().save(this);
    Settings::instance().save();
    m_closingAll = true;
    event->accept();
}

void MainWindow::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls()) {
        event->acceptProposedAction();
    }
}

void MainWindow::dropEvent(QDropEvent *event)
{
    const QMimeData *mimeData = event->mimeData();
    if (mimeData->hasUrls()) {
        for (const QUrl &url : mimeData->urls()) {
            if (url.isLocalFile()) {
                openDroppedPath(url.toLocalFile());  // a folder becomes the pane's root
            }
        }
    }
}

void MainWindow::onTabCloseRequested(int index)
{
    // Both panes' tab bars connect here. Route by the sender, not by focus:
    // a close on tab bar 1 must close pane 1's tab even when pane 2 has focus.
    TabWidget *tw = qobject_cast<TabWidget*>(sender());
    closeTab(tw ? tw : activeTabWidget(), index);
}

void MainWindow::onDocumentModified(bool modified)
{
    Q_UNUSED(modified);
    Document *doc = qobject_cast<Document*>(sender());
    if (!doc) {
        return;
    }

    updateTabTextForDocument(doc);
    updateWindowTitle();
    updateMenuState();
}

void MainWindow::onCursorPositionChanged()
{
    updateStatusBar();
}

void MainWindow::undo()
{
    Editor *editor = currentEditor();
    if (editor) {
        editor->undo();
    }
}

void MainWindow::redo()
{
    Editor *editor = currentEditor();
    if (editor) {
        editor->redo();
    }
}

void MainWindow::cut()
{
    Editor *editor = currentEditor();
    if (editor) {
        editor->cut();
    }
}

void MainWindow::copy()
{
    Editor *editor = currentEditor();
    if (editor) {
        editor->copy();
    }
}

void MainWindow::paste()
{
    Editor *editor = currentEditor();
    if (editor) {
        editor->paste();
    }
}

void MainWindow::selectAll()
{
    Editor *editor = currentEditor();
    if (editor) {
        editor->selectAll();
    }
}

void MainWindow::printFile()
{
    Editor *editor = currentEditor();
    if (!editor) return;
    // The preview lays out the whole text: minutes for a LargeFile view (B2).
    if (isLargeFileView(editor)) {
        showNotification(largeFileRefusal(tr("Print")));
        return;
    }

    QPrinter printer(QPrinter::HighResolution);
    QPrintPreviewDialog preview(&printer, this);
    connect(&preview, &QPrintPreviewDialog::paintRequested, this, [this, editor](QPrinter *p) {
        printDocument(p, editor);
    });
    preview.exec();
}

void MainWindow::printDocument(QPrinter *printer, Editor *editor)
{
    if (!printer || !editor) return;
    editor->printPages(printer);
}

void MainWindow::duplicateLine()
{
    Editor *editor = writableEditor();
    if (editor) {
        editor->duplicateLine();
    }
}

void MainWindow::deleteLine()
{
    Editor *editor = writableEditor();
    if (editor) {
        editor->deleteLine();
    }
}

void MainWindow::moveLineUp()
{
    Editor *editor = writableEditor();
    if (editor) {
        editor->moveLineUp();
    }
}

void MainWindow::moveLineDown()
{
    Editor *editor = writableEditor();
    if (editor) {
        editor->moveLineDown();
    }
}

void MainWindow::toggleComment()
{
    Editor *editor = writableEditor();
    if (editor) {
        editor->toggleComment();
    }
}

void MainWindow::removeDuplicateLines()
{
    Editor *editor = writableEditor();
    if (editor) {
        editor->removeDuplicateLines();
    }
}

void MainWindow::joinLines()
{
    Editor *editor = writableEditor();
    if (editor) {
        editor->joinLines();
    }
}

void MainWindow::toUpperCase()
{
    Editor *editor = writableEditor();
    if (editor) {
        editor->toUpperCase();
    }
}

void MainWindow::toLowerCase()
{
    Editor *editor = writableEditor();
    if (editor) {
        editor->toLowerCase();
    }
}

void MainWindow::find()
{
    ensureSearchDialog();
    fillSearchFromSelection();
    m_searchDialog->showTab(0);
    m_searchDialog->show();
    m_searchDialog->raise();
    m_searchDialog->activateWindow();
}

void MainWindow::findNext()
{
    findWithDialog(false);
}

void MainWindow::findPrevious()
{
    findWithDialog(true);
}

void MainWindow::replace()
{
    ensureSearchDialog();
    fillSearchFromSelection();
    m_searchDialog->showTab(1);
    m_searchDialog->show();
    m_searchDialog->raise();
    m_searchDialog->activateWindow();
}

void MainWindow::showIncrementalSearch()
{
    m_incrementalSearchBar->activate();
}

void MainWindow::onSearchResultActivated(const QString &filePath, int line)
{
    if (!filePath.isEmpty()) {
        openFile(filePath);
    }
    Editor *e = currentEditor();
    if (e) {
        e->goToLine(line);
    }
}

void MainWindow::onFindAllInCurrent()
{
    Editor *e = currentEditor();
    if (!e || !m_searchDialog || !dialogPatternIsValid()) return;
    const std::optional<QVector<QPair<int, int>>> scope = searchScope(e);  // whole text, or "In selection"
    if (!scope) return;

    m_searchResultsPanel->clear();
    // Each result names its Document (B2). The whole text needs no filter.
    const int hits = addFindAllResults(e, m_searchDialog->inSelection() ? *scope : QVector<QPair<int, int>>());
    m_searchResultsPanel->setHeader(m_searchDialog->searchText(), hits, 1);
    m_searchResultsDock->show();
}

void MainWindow::onFindAllInAllOpen()
{
    if (!m_searchDialog || !dialogPatternIsValid()) return;

    m_searchResultsPanel->clear();

    int totalHits = 0;
    int totalFiles = 0;

    // Both panes, each document once (it can be shown in both).
    QSet<Document *> seen;
    for (Editor *e : allEditors()) {
        if (!e->document() || seen.contains(e->document()))
            continue;
        seen.insert(e->document());
        const int hits = addFindAllResults(e);
        totalHits += hits;
        totalFiles += hits ? 1 : 0;
    }

    m_searchResultsPanel->setHeader(m_searchDialog->searchText(),
                                     totalHits, totalFiles);
    m_searchResultsDock->show();
}

void MainWindow::onFindInFiles()
{
    if (!m_searchDialog || !dialogPatternIsValid()) return;

    SearchEngine *engine = new SearchEngine(this);

    m_searchResultsPanel->clear();
    m_searchResultsDock->show();

    connect(engine, &SearchEngine::fileSearchResult, this, [this](const SearchResult &result) {
        m_searchResultsPanel->addResult(result);
    });

    connect(engine, &SearchEngine::fileSearchFinished, this,
            [this, engine](int totalHits, int totalFiles) {
        m_searchResultsPanel->setHeader(m_searchDialog ? m_searchDialog->searchText() : QString(),
                                         totalHits, totalFiles);
        engine->deleteLater();
    });

    engine->findInFiles({m_searchDialog->directory(),
                         m_searchDialog->searchText(),
                         m_searchDialog->fileFilter(),
                         m_searchDialog->searchOptions(),
                         m_searchDialog->recursive(),
                         m_searchDialog->includeHidden()});
}

void MainWindow::onCountRequested()
{
    Editor *e = currentEditor();
    if (!e || !m_searchDialog || !dialogPatternIsValid()) return;
    const std::optional<QVector<QPair<int, int>>> scope = searchScope(e);  // whole text, or "In selection"
    if (!scope) return;

    SearchEngine engine;
    const QString text = e->rawText();
    int count = 0;
    for (const QPair<int, int> &range : *scope)  // each row of a column selection
        count += engine.matchCountIn(text, range.first, range.second,
                                     m_searchDialog->searchText(), m_searchDialog->searchOptions());
    QMessageBox::information(this, tr("Count"),
                             tr("%1 matches found").arg(count));
}

// Typing searches from the selection start, so the match under the caret
// grows ("a" then "ab") instead of being skipped.
void MainWindow::onIncrementalSearchChanged(const QString &text)
{
    Editor *e = currentEditor();
    if (!e || text.isEmpty()) return;
    incrementalFind(false, e->selectionRange().first);
}

void MainWindow::goToLineDialog()
{
    Editor *editor = currentEditor();
    if (!editor) {
        return;
    }

    bool ok;
    int line = QInputDialog::getInt(this, tr("Go to Line"), tr("Line number:"),
                                    1, 1, INT_MAX, 1, &ok);
    if (ok) {
        goToLine(line);
    }
}

void MainWindow::toggleWordWrap()
{
    bool wrap = !Settings::instance().wordWrap();
    Settings::instance().setWordWrap(wrap);

    for (int i = 0; i < m_tabWidget->count(); ++i) {
        Editor *editor = qobject_cast<Editor*>(m_tabWidget->widget(i));
        if (editor) {
            editor->setWordWrapEnabled(wrap);
        }
    }
}

void MainWindow::toggleLineNumbers()
{
    bool show = !Settings::instance().showLineNumbers();
    Settings::instance().setShowLineNumbers(show);

    for (int i = 0; i < m_tabWidget->count(); ++i) {
        Editor *editor = qobject_cast<Editor*>(m_tabWidget->widget(i));
        if (editor) {
            editor->setLineNumbersVisible(show);
        }
    }
}

void MainWindow::toggleTerminal()
{
    if (m_terminalDock) {
        m_terminalDock->setVisible(!m_terminalDock->isVisible());
    }
}

void MainWindow::zoomIn()
{
    Editor *editor = currentEditor();
    if (editor) {
        editor->zoomIn();
    }
}

void MainWindow::zoomOut()
{
    Editor *editor = currentEditor();
    if (editor) {
        editor->zoomOut();
    }
}

void MainWindow::resetZoom()
{
    Editor *editor = currentEditor();
    if (editor) {
        editor->resetZoom();
    }
}

QString MainWindow::aboutText()
{
    // nowrap: the narrow About box otherwise breaks the name from the version.
    return tr("<h2 style=\"white-space:nowrap\">PrimeEdit %2</h2>"
              "<p>A fast, native text editor for Linux.</p>"
              "<p>Built with Qt %1</p>").arg(QT_VERSION_STR, QCoreApplication::applicationVersion());
}

void MainWindow::showAbout()
{
    QMessageBox::about(this, tr("About PrimeEdit"), aboutText());
}

void MainWindow::showPreferences()
{
    if (!m_preferencesDialog) {
        m_preferencesDialog = new PreferencesDialog(this);
    }
    m_preferencesDialog->show();
    m_preferencesDialog->raise();
    m_preferencesDialog->activateWindow();
}

// Settings > Style Configurator (spec 2026-12-01 §3.3 T5). Modeless, as in
// Notepad++; one per window, reopened on the theme that is active now.
void MainWindow::showStyleConfigurator()
{
    auto *dialog = findChild<ThemeEditorDialog *>();
    if (!dialog) {
        dialog = new ThemeEditorDialog(this);
    }
    if (!dialog->isVisible()) {
        dialog->setTheme(ThemeManager::instance().currentTheme());
    }
    dialog->show();
    dialog->raise();
    dialog->activateWindow();
}

void MainWindow::showCommandPalette()
{
    if (!m_commandPalette) {
        m_commandPalette = new CommandPalette(this);
        populateCommandPalette();
    }
    m_commandPalette->showAndFocus();
}

void MainWindow::populateCommandPalette()
{
    if (!m_commandPalette) return;

    m_commandPalette->clearActions();

    // Add all actions from menus
    // File menu
    for (QAction *action : m_fileMenu->actions()) {
        if (!action->isSeparator() && !action->text().isEmpty()) {
            m_commandPalette->addAction(action, tr("File"));
        }
    }

    // Edit menu
    for (QAction *action : m_editMenu->actions()) {
        if (!action->isSeparator() && !action->text().isEmpty()) {
            if (action->menu()) {
                // Submenu - add its actions
                for (QAction *subAction : action->menu()->actions()) {
                    if (!subAction->isSeparator() && !subAction->text().isEmpty()) {
                        m_commandPalette->addAction(subAction, tr("Edit"));
                    }
                }
            } else {
                m_commandPalette->addAction(action, tr("Edit"));
            }
        }
    }

    // Search menu
    for (QAction *action : m_searchMenu->actions()) {
        if (!action->isSeparator() && !action->text().isEmpty()) {
            m_commandPalette->addAction(action, tr("Search"));
        }
    }

    // View menu
    for (QAction *action : m_viewMenu->actions()) {
        if (!action->isSeparator() && !action->text().isEmpty()) {
            m_commandPalette->addAction(action, tr("View"));
        }
    }

    // Tools menu
    for (QAction *action : m_toolsMenu->actions()) {
        if (!action->isSeparator() && !action->text().isEmpty()) {
            m_commandPalette->addAction(action, tr("Tools"));
        }
    }

    // Help menu
    for (QAction *action : m_helpMenu->actions()) {
        if (!action->isSeparator() && !action->text().isEmpty()) {
            m_commandPalette->addAction(action, tr("Help"));
        }
    }
}

void MainWindow::startRecordingMacro()
{
    MacroRecorder::instance().startRecording();
    statusBar()->showMessage(tr("Recording macro... (Shift+F9 to stop)"), 0);
}

void MainWindow::stopRecordingMacro()
{
    MacroRecorder::instance().stopRecording();
    QString desc = MacroRecorder::instance().currentMacroDescription();
    statusBar()->showMessage(tr("Macro recording stopped: %1").arg(desc), 5000);
}

void MainWindow::playbackMacro()
{
    Editor *editor = currentEditor();
    if (!editor) {
        QMessageBox::warning(this, tr("Playback Macro"),
                             tr("No active editor to playback macro."));
        return;
    }

    if (MacroRecorder::instance().isRecording()) {
        QMessageBox::warning(this, tr("Playback Macro"),
                             tr("Cannot playback while recording. Stop recording first."));
        return;
    }

    MacroRecorder::instance().playback(editor);
    statusBar()->showMessage(tr("Macro playback complete"), 3000);
}

void MainWindow::saveMacro()
{
    bool ok;
    QString name = QInputDialog::getText(this, tr("Save Macro"),
                                          tr("Macro name:"), QLineEdit::Normal,
                                          "", &ok);
    if (ok && !name.isEmpty()) {
        MacroRecorder::instance().saveMacro(name);
        statusBar()->showMessage(tr("Macro saved: %1").arg(name), 3000);
    }
}

void MainWindow::loadMacro()
{
    QStringList macros = MacroRecorder::instance().savedMacroNames();
    if (macros.isEmpty()) {
        QMessageBox::information(this, tr("Load Macro"),
                                  tr("No saved macros found."));
        return;
    }

    bool ok;
    QString name = QInputDialog::getItem(this, tr("Load Macro"),
                                          tr("Select macro:"), macros,
                                          0, false, &ok);
    if (ok && !name.isEmpty()) {
        MacroRecorder::instance().loadMacro(name);
        QString desc = MacroRecorder::instance().currentMacroDescription();
        statusBar()->showMessage(tr("Macro loaded: %1 - %2").arg(name, desc), 5000);
    }
}

void MainWindow::runMacroMultipleTimes()
{
    MacroDialog dialog(this);
    if (dialog.exec() != QDialog::Accepted) return;

    // A run can close the editor (playback processes events): stop then.
    QPointer<Editor> editor = currentEditor();
    if (!editor) return;

    if (dialog.runUntilEnd()) {
        int lastLine = editor->lineCount();
        while (editor && editor->currentLine() < lastLine) {
            int prevLine = editor->currentLine();
            MacroRecorder::instance().playback(editor);
            if (!editor || editor->currentLine() == prevLine) break;
        }
    } else {
        for (int i = 0; i < dialog.runCount() && editor; ++i) {
            MacroRecorder::instance().playback(editor);
        }
    }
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

void MainWindow::updateWindowTitle()
{
    Editor *editor = currentEditor();
    if (editor && editor->document()) {
        Document *doc = editor->document();
        QString title = doc->displayName();
        if (doc->isModified()) {
            title += " *";
        }
        if (!doc->isUntitled()) {
            title += " - " + doc->filePath();
        }
        title += " - PrimeEdit";
        setWindowTitle(title);
    } else {
        setWindowTitle("PrimeEdit");
    }
}

void MainWindow::updateStatusBar()
{
    Editor *editor = currentEditor();
    if (editor) {
        m_statusBar->updateFromEditor(editor);
    } else {
        m_statusBar->clear();
    }
}

void MainWindow::updateMenuState()
{
    Editor *editor = currentEditor();
    bool hasEditor = (editor != nullptr);
    bool hasSelection = hasEditor && editor->hasSelection();
    bool isModified = hasEditor && editor->document() && editor->document()->isModified();

    // Undo/redo state from the editor
    const bool canUndo = hasEditor && editor->canUndo();
    const bool canRedo = hasEditor && editor->canRedo();

    // File operations. A partial view cannot be saved or converted (D3).
    const bool saveable = hasEditor && editor->document() && !editor->document()->isPartialView();
    if (m_saveAction) m_saveAction->setEnabled(isModified && saveable);
    if (m_saveAsAction) m_saveAsAction->setEnabled(saveable);
    if (m_saveAllAction) m_saveAllAction->setEnabled(anySaveableModified());
    syncEncodingMenu(saveable && isConvertible(editor->document()));
    if (m_closeAction) m_closeAction->setEnabled(hasEditor);
    if (m_printAction) m_printAction->setEnabled(hasEditor && !isLargeFileView(editor));

    // Edit operations
    if (m_undoAction) m_undoAction->setEnabled(canUndo);
    if (m_redoAction) m_redoAction->setEnabled(canRedo);
    if (m_cutAction) m_cutAction->setEnabled(hasSelection);
    if (m_copyAction) m_copyAction->setEnabled(hasSelection);
    syncPasteActions();

    // Search
    if (m_findAction) m_findAction->setEnabled(hasEditor);
    if (m_replaceAction) m_replaceAction->setEnabled(hasEditor);

    // View
    if (m_zoomInAction) m_zoomInAction->setEnabled(hasEditor);
    if (m_zoomOutAction) m_zoomOutAction->setEnabled(hasEditor);

    // Toggle state sync on tab change
    if (m_wordWrapAction && hasEditor)
        m_wordWrapAction->setChecked(editor->wordWrapEnabled());
    if (m_showWhitespaceAction && hasEditor)
        m_showWhitespaceAction->setChecked(editor->showWhitespace());
    if (m_showEOLAction && hasEditor)
        m_showEOLAction->setChecked(editor->showEOL());
    if (m_showIndentGuideAction && hasEditor)
        m_showIndentGuideAction->setChecked(editor->showIndentGuide());

    // Bookmarks
    if (m_toggleBookmarkAction) m_toggleBookmarkAction->setEnabled(hasEditor);
    if (m_nextBookmarkAction) m_nextBookmarkAction->setEnabled(hasEditor);
    if (m_prevBookmarkAction) m_prevBookmarkAction->setEnabled(hasEditor);
    if (m_clearBookmarksAction) m_clearBookmarksAction->setEnabled(hasEditor);

    // Folding
    bool canFold = hasEditor && editor->foldingEnabled();
    for (QAction *action : m_foldActions) action->setEnabled(canFold);

    // Line operations
    if (m_toggleCommentAction) m_toggleCommentAction->setEnabled(hasEditor);
    if (m_duplicateLineAction) m_duplicateLineAction->setEnabled(hasEditor);
    if (m_deleteLineAction) m_deleteLineAction->setEnabled(hasEditor);

    // Menus
    if (m_encodingMenu) m_encodingMenu->setEnabled(hasEditor);
    if (m_languageMenu) m_languageMenu->setEnabled(hasEditor);
}

Editor *MainWindow::createEditor(Document *document)
{
    Editor *editor = new Editor(document, this);

    connect(document, &Document::modifiedChanged, this, &MainWindow::onDocumentModified);
    connect(editor, &Editor::cursorPositionChanged, this, &MainWindow::onCursorPositionChanged);
    // An EOL conversion and its Undo/Redo, from any view: queued, because
    // Undo reports it from inside Scintilla's step.
    connect(document, &Document::lineEndingChanged, editor, [this, editor]() {
        if (currentEditor() == editor) m_statusBar->updateFromEditor(editor);
    }, Qt::QueuedConnection);

    // Forward editor events to plugin system
    connect(editor, &Editor::textChanged, this, []() {
        PluginManager::instance().broadcastTextChanged();
    });
    // 3.8.8: no selection string for a LargeFile view, nor with no plugin.
    connect(editor, &Editor::selectionChanged, this, [editor]() {
        if (editor->document()->isPartialView() || PluginManager::instance().plugins().isEmpty()) return;
        PluginManager::instance().broadcastSelectionChanged(editor->selectedText());
    });

    // Undo/redo state tracking
    connect(editor, &Editor::undoAvailable, this, [this](bool available) {
        if (m_undoAction) m_undoAction->setEnabled(available);
    });
    connect(editor, &Editor::redoAvailable, this, [this](bool available) {
        if (m_redoAction) m_redoAction->setEnabled(available);
    });

    // Selection state for Cut/Copy
    connect(editor, &Editor::selectionChanged, this, [this]() {
        Editor *e = currentEditor();
        bool hasSel = e && e->hasSelection();
        if (m_cutAction) m_cutAction->setEnabled(hasSel);
        if (m_copyAction) m_copyAction->setEnabled(hasSel);
    });
    prepareNppViewState(editor);  // Show Wrap Symbol, sync scrolling
    connectPreviewPins(editor);   // folder pane preview tabs (mainwindow_preview.cpp)

    return editor;
}

int MainWindow::findEditorIndex(Editor *editor) const
{
    for (int i = 0; i < m_tabWidget->count(); ++i) {
        if (m_tabWidget->widget(i) == editor) {
            return i;
        }
    }
    if (m_tabWidget2) {
        for (int i = 0; i < m_tabWidget2->count(); ++i) {
            if (m_tabWidget2->widget(i) == editor) {
                return i;
            }
        }
    }
    return -1;
}

int MainWindow::findEditorIndex(Document *document) const
{
    for (int i = 0; i < m_tabWidget->count(); ++i) {
        Editor *editor = qobject_cast<Editor*>(m_tabWidget->widget(i));
        if (editor && editor->document() == document) {
            return i;
        }
    }
    if (m_tabWidget2) {
        for (int i = 0; i < m_tabWidget2->count(); ++i) {
            Editor *editor = qobject_cast<Editor*>(m_tabWidget2->widget(i));
            if (editor && editor->document() == document) {
                return i;
            }
        }
    }
    return -1;
}

void MainWindow::updateTabTextForDocument(Document *doc)
{
    if (!doc) return;
    auto updateInWidget = [&](TabWidget *tw) {
        if (!tw) return;
        for (int i = 0; i < tw->count(); ++i) {
            Editor *e = qobject_cast<Editor*>(tw->widget(i));
            if (e && e->document() == doc) {
                QString title = doc->displayName();
                if (doc->isModified()) title += " *";
                tw->setTabText(i, title);

                // Update icon: tint red when modified, restore when saved
                QString filePath = doc->filePath();
                if (doc->isModified()) {
                    tw->setTabIcon(i, TabBar::badgeIcon(QColor("#e53935"), QStringLiteral("MOD")));
                } else {
                    tw->setTabIcon(i, TabBar::iconForFile(filePath));
                }
            }
        }
    };
    updateInWidget(m_tabWidget);
    updateInWidget(m_tabWidget2);
}

// ============================================================
// Split view implementation
// ============================================================

TabWidget *MainWindow::activeTabWidget() const
{
    if (m_tabWidget2) {
        // Try focus-based detection first
        QWidget *focused = QApplication::focusWidget();
        if (focused) {
            QWidget *parent = focused;
            while (parent) {
                if (parent == m_tabWidget2) return m_tabWidget2;
                if (parent == m_tabWidget) return m_tabWidget;
                parent = parent->parentWidget();
            }
        }
        // Fall back to last known active (handles menus/dialogs)
        if (m_lastActiveTabWidget && m_lastActiveTabWidget == m_tabWidget2)
            return m_tabWidget2;
    }
    return m_tabWidget;
}

TabWidget *MainWindow::inactiveTabWidget() const
{
    if (!m_tabWidget2) return nullptr;
    return (activeTabWidget() == m_tabWidget) ? m_tabWidget2 : m_tabWidget;
}

void MainWindow::connectTabWidget(TabWidget *tw)
{
    connectBulkClose(tw);
    connectTabPins(tw);
    if (tw == m_tabWidget) {
        connect(tw, &QTabWidget::currentChanged,
                this, &MainWindow::onTabChanged);
        connect(tw, &QTabWidget::tabCloseRequested,
                this, &MainWindow::onTabCloseRequested);
    } else {
        connect(tw, &QTabWidget::currentChanged,
                this, &MainWindow::onTab2Changed);
        connect(tw, &QTabWidget::tabCloseRequested,
                this, &MainWindow::onTabCloseRequested);
    }
}

void MainWindow::splitView(Qt::Orientation orientation)
{
    if (m_tabWidget2) {
        // Already split — just change orientation
        m_splitter->setOrientation(orientation);
        return;
    }

    m_splitter->setOrientation(orientation);

    m_tabWidget2 = new TabWidget(this);
    m_splitter->addWidget(m_tabWidget2);
    connectTabWidget(m_tabWidget2);
    // Half each, as Notepad++ splits; the new pane's size hint alone gave it a
    // tenth of the window (B15).
    const int total = orientation == Qt::Horizontal ? m_splitter->width() : m_splitter->height();
    m_splitter->setSizes({total / 2, total - total / 2});
    syncScrollActionsToSplit();
    // The new pane starts empty. Splitting never clones the current document:
    // a Document is shown by at most one editor (spec D5).
}

void MainWindow::unsplit()
{
    if (!m_tabWidget2) return;

    // Move all tabs from m_tabWidget2 to m_tabWidget
    while (m_tabWidget2->count() > 0) {
        QWidget *w = m_tabWidget2->widget(0);
        QString title = m_tabWidget2->tabText(0);
        QIcon icon = m_tabWidget2->tabIcon(0);
        m_tabWidget2->removeTab(0);
        int idx = m_tabWidget->addTab(w, icon, title);
        Q_UNUSED(idx);
        pinPreviewTab(qobject_cast<Editor *>(w));  // pane 1 keeps one preview (C2)
    }

    // Deferred: a close chosen from pane 2's own tab menu reaches here while
    // that menu, a child of the pane's tab bar, is still on the stack (B1).
    TabWidget *closed = m_tabWidget2;
    m_tabWidget2 = nullptr;
    disconnect(closed, nullptr, this, nullptr);
    closed->hide();
    // Out of the splitter now, so a split made before the deferred delete
    // runs sees only pane 1. Children, the running menu among them, stay.
    closed->setParent(nullptr);
    closed->deleteLater();

    focusCurrentEditorIn(m_tabWidget);
    onTabChanged(m_tabWidget->currentIndex());  // status bar and panels (B6)
    syncScrollActionsToSplit();
}

void MainWindow::splitVertical()
{
    splitView(Qt::Horizontal); // side by side
}

void MainWindow::splitHorizontal()
{
    splitView(Qt::Vertical); // one above other
}

void MainWindow::closeSplit()
{
    unsplit();
}

void MainWindow::focusOtherSplit()
{
    if (!m_tabWidget2) return;

    TabWidget *other = inactiveTabWidget();
    if (other && other->currentWidget()) {
        other->currentWidget()->setFocus();
    }
}

void MainWindow::onTab2Changed(int index)
{
    Q_UNUSED(index);
    // Only update if the second tab widget is focused
    if (activeTabWidget() == m_tabWidget2) {
        focusCurrentEditorIn(m_tabWidget2);
        updateWindowTitle();
        updateStatusBar();
        updateMenuState();

        if (m_documentMap) {
            m_documentMap->setEditor(currentEditor());
        }
        if (m_functionListDock && m_functionListDock->isVisible()
            && m_functionList) {
            m_functionList->setEditor(currentEditor());
        }
        if (m_lspBridge) {
            m_lspBridge->onEditorChanged(currentEditor());
        }
        if (m_markdownMode) {
            m_markdownMode->setActiveEditor(currentEditor());
        }
        showPendingReloadBar();
        noteTabActivated();
        revealInFolderPane();
    }
}

void MainWindow::checkUnsplitNeeded()
{
    if (m_tabWidget2 && m_tabWidget2->count() == 0) {
        unsplit();
    }
}

// ================================================================
// Plugin system
// ================================================================

/**
 * Concrete EditorAPI that delegates to MainWindow's current editor.
 */
class MainWindowEditorAPI : public EditorAPI
{
public:
    explicit MainWindowEditorAPI(MainWindow *mw) : m_mw(mw) {}

    QString currentText() const override
    {
        Editor *ed = m_mw->currentEditor();
        return ed ? ed->toPlainText() : QString();
    }

    void setText(const QString &text) override
    {
        Editor *ed = m_mw->currentEditor();
        if (ed) {
            ed->selectAll();
            ed->insertText(text);
        }
    }

    void insertText(const QString &text) override
    {
        Editor *ed = m_mw->currentEditor();
        if (ed) {
            ed->insertText(text);
        }
    }

    QString selectedText() const override
    {
        Editor *ed = m_mw->currentEditor();
        return ed ? ed->selectedText() : QString();
    }

    void replaceSelection(const QString &text) override
    {
        Editor *ed = m_mw->currentEditor();
        if (ed) {
            ed->replaceSelection(text);
        }
    }

    int cursorPosition() const override
    {
        Editor *ed = m_mw->currentEditor();
        return ed ? ed->cursorPosition() : 0;
    }

    void setCursorPosition(int pos) override
    {
        Editor *ed = m_mw->currentEditor();
        if (ed) {
            ed->setCursorPosition(pos);
        }
    }

    int cursorLine() const override
    {
        Editor *ed = m_mw->currentEditor();
        return ed ? ed->currentLine() : 0;
    }

    int cursorColumn() const override
    {
        Editor *ed = m_mw->currentEditor();
        return ed ? ed->currentColumn() : 0;
    }

    QString currentFilePath() const override
    {
        Editor *ed = m_mw->currentEditor();
        if (ed && ed->document()) {
            return ed->document()->filePath();
        }
        return QString();
    }

    QString currentLanguage() const override
    {
        Editor *ed = m_mw->currentEditor();
        return ed ? ed->language() : QString();
    }

    void openFile(const QString &path) override
    {
        m_mw->openFile(path);
    }

    void saveCurrentFile() override
    {
        m_mw->saveFile();
    }

    void addMenuItem(const QString &menuPath, const QString &label,
                     std::function<void()> callback) override
    {
        Q_UNUSED(menuPath);
        Q_UNUSED(label);
        Q_UNUSED(callback);
        // TODO(PLUGIN-1): Implement dynamic menu registration
    }

    void addToolBarButton(const QString &iconPath, const QString &tooltip,
                          std::function<void()> callback) override
    {
        Q_UNUSED(iconPath);
        Q_UNUSED(tooltip);
        Q_UNUSED(callback);
        // TODO(PLUGIN-2): Implement dynamic toolbar registration
    }

    void showStatusMessage(const QString &message, int timeoutMs) override
    {
        if (m_mw->statusBar()) {
            m_mw->statusBar()->showMessage(message, timeoutMs);
        }
    }

    QVariant pluginSetting(const QString &key,
                           const QVariant &defaultValue) const override
    {
        QSettings settings;
        return settings.value("PluginSettings/" + key, defaultValue);
    }

    void setPluginSetting(const QString &key, const QVariant &value) override
    {
        QSettings settings;
        settings.setValue("PluginSettings/" + key, value);
    }

private:
    MainWindow *m_mw;
};

void MainWindow::initPluginSystem()
{
    m_editorAPI = new MainWindowEditorAPI(this);
    PluginManager::instance().setEditorAPI(m_editorAPI);
    PluginManager::instance().loadPlugins();
}

void MainWindow::showPluginDialog()
{
    if (!m_pluginDialog) {
        m_pluginDialog = new PluginDialog(this);
    }
    m_pluginDialog->exec();
}

