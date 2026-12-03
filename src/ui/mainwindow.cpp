// MainWindow: construction, the central area and docks, the status bar
// and shortcuts, and the window title and menu state. The rest of the
// window lives in the themed mainwindow_*.cpp files.
#include "mainwindow.h"
#include "ui/untrustedtext.h"
#include "markdownmode.h"
#include "tabwidget.h"
#include "editor.h"
#include "theme.h"
#include "lspbridge.h"
#include "core/llmevaluator.h"
#include "statusbar.h"
#include "searchresultspanel.h"
#include "incrementalsearchbar.h"
#include "terminalwidget.h"
#include "toolbarmanager.h"
#include "notificationbar.h"
#include "documentmap.h"
#include "functionlist.h"
#include "evalresultwidget.h"
#include "core/documentmanager.h"
#include "core/pluginmanager.h"
#include "utils/settings.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QIcon>
#include <QMimeData>
#include <QShortcut>
#include <QUrl>
#include <QVBoxLayout>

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
    disconnect(m_eval.editorClosed);
}

void MainWindow::setupUi()
{
    setWindowTitle("PrimeEdit");
    setWindowIcon(QIcon(":/icons/prime_edit_icon.png"));
    resize(1200, 800);
    setAcceptDrops(true);

    m_tabWidget = new TabWidget(this);
    setupCentralWidget();
    setupDocks();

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
        if (m_eval.result) m_eval.result->hide();
        statusBar()->showMessage(tr("Evaluation error: %1").arg(err), 5000);
    });

    connectSettingsSignals();
}

// The incremental search bar and notification bar above the splitter that
// holds the tab widgets (a second one is added by splitView).
void MainWindow::setupCentralWidget()
{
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
}

void MainWindow::setupDocks()
{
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
}

void MainWindow::connectSettingsSignals()
{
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

void MainWindow::setupToolBar()
{
    ToolbarManager *toolbarMgr = new ToolbarManager(this, this);
    toolbarMgr->createToolbars();
    m_mainToolBar = toolbarMgr->toolbar();
    m_actions.toolbarPaste = toolbarMgr->action(QStringLiteral("paste"));
}

// Edit > Paste and the toolbar's Paste follow Editor::canPaste (B13).
void MainWindow::syncPasteActions()
{
    Editor *editor = currentEditor();
    const bool canPaste = editor && editor->canPaste();
    if (m_actions.paste) m_actions.paste->setEnabled(canPaste);
    if (m_actions.toolbarPaste) m_actions.toolbarPaste->setEnabled(canPaste);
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

    // File operations. A partial view cannot be saved or converted (D3).
    const bool saveable = hasEditor && editor->document() && !editor->document()->isPartialView();
    if (m_actions.save) m_actions.save->setEnabled(isModified && saveable);
    if (m_actions.saveAs) m_actions.saveAs->setEnabled(saveable);
    if (m_actions.saveAll) m_actions.saveAll->setEnabled(anySaveableModified());
    syncEncodingMenu(saveable && isConvertible(editor->document()));
    if (m_actions.print) m_actions.print->setEnabled(hasEditor && !isLargeFileView(editor));

    // Edit operations: undo/redo state from the editor
    if (m_actions.undo) m_actions.undo->setEnabled(hasEditor && editor->canUndo());
    if (m_actions.redo) m_actions.redo->setEnabled(hasEditor && editor->canRedo());
    if (m_actions.cut) m_actions.cut->setEnabled(hasSelection);
    if (m_actions.copy) m_actions.copy->setEnabled(hasSelection);
    syncPasteActions();

    // Close, Search, Zoom, Bookmarks and the line operations
    for (QAction *action : m_actions.needingEditor()) {
        if (action) action->setEnabled(hasEditor);
    }

    // Toggle state sync on tab change
    if (m_actions.wordWrap && hasEditor)
        m_actions.wordWrap->setChecked(editor->wordWrapEnabled());
    if (m_showWhitespaceAction && hasEditor)
        m_showWhitespaceAction->setChecked(editor->showWhitespace());
    if (m_showEOLAction && hasEditor)
        m_showEOLAction->setChecked(editor->showEOL());
    if (m_showIndentGuideAction && hasEditor)
        m_showIndentGuideAction->setChecked(editor->showIndentGuide());

    // Folding
    bool canFold = hasEditor && editor->foldingEnabled();
    for (QAction *action : m_foldActions) action->setEnabled(canFold);

    // Menus
    if (m_encodingMenu) m_encodingMenu->setEnabled(hasEditor);
    if (m_languageMenu) m_languageMenu->setEnabled(hasEditor);
}
