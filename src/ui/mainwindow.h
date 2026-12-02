#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QTabWidget>
#include <QMenu>
#include <QMenuBar>
#include <QToolBar>
#include <QStatusBar>
#include <QLabel>
#include <QSplitter>
#include <QDockWidget>
#include <QHash>
#include <QMap>
#include <QSet>
#include <QPointer>
#include "../core/remoteconnection.h"
#include "../core/remotefilestore.h"

#include <memory>
#include "../core/document.h"
#include "transformscope.h"
#include "../core/openoptions.h"
#include <optional>

namespace CodecTransforms { enum class HashAlgorithm; }

class QPrinter;
class QTimer;
class Editor;
class Document;
enum class SaveResult;
class TabWidget;
class LSPBridge;
class StatusBarWidget;
class SearchDialog;
class SearchResultsPanel;
class IncrementalSearchBar;
class PreferencesDialog;
class CommandPalette;
class TerminalWidget;
class NotificationBar;
class DocumentMapWidget;
class FunctionListPanel;
class LLMEvaluator;
class EvalResultWidget;
class EditorAPI;
class PluginDialog;
class FileExplorer;
struct Location;


// Language > Auto-detect without its content guesses: file name, extension,
// then shebang (mainwindow.cpp). A rename that changes the extension uses it
// too (folder pane Stage 2, mainwindow_fileops.cpp).
QString detectedLanguage(Document *doc, const QString &path);

// Everything the save-failure message depends on, so its wording can be
// tested without a Document that really failed.
struct SaveFailureInfo {
    QString displayName;
    Document::DiskState diskState = Document::DiskState::Unchanged;
    QString recoveryPath;
    QString error;
};

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);

    // The Help > About text; public so a test can check the version it shows.
    static QString aboutText();
    ~MainWindow() override;

    // Navigation
    int currentTabIndex() const;
    void setCurrentTabIndex(int index);
    Editor *currentEditor() const;

    // Tab access
    TabWidget *tabWidget() const { return m_tabWidget; }
    bool isSplit() const { return m_tabWidget2 != nullptr; }
    // The plugin-facing editor API (spec 3.8.7), reachable for tests.
    EditorAPI *editorAPI() const { return m_editorAPI; }
    // Editors of both panes. Anything that must reach every open document
    // (session, unsaved cache, settings) iterates this, not one tab widget.
    QList<Editor*> allEditors() const;

    // Command-line options for an opened file (-n -c -p -l -ro). Read-only
    // lasts until the file is reloaded and is never saved in the session.
    void applyOpenOptions(Editor *editor, const OpenOptions &options);

    // Informational message in the notification bar, with no Yes/No question.
    void showNotification(const QString &message);
    // Waits behind a notice that asks the user something (NotificationBar).
    void showNotificationWhenFree(const QString &message);
    // Find References' answer (LSPBridge): one group in Search Results, or a
    // status-bar message when there is none (mainwindow_npp_view.cpp).
    void showReferenceResults(const QVector<Location> &locations);
    // The Save Failed text: says the file is unchanged only when it is.
    static QString saveFailureMessage(const SaveFailureInfo &info);

    // Periodic session.json write (spec P1.10). main.cpp enables it only after
    // restoreAndOpen() returns; enabling rebases the corrupt-file hold.
    void setSessionAutosaveEnabled(bool enabled);
    bool sessionAutosaveActive() const;
    // Tests only: the autosave interval in ms (default 5000).
    static void setSessionAutosaveIntervalForTest(int ms);

    // Folder pane (spec 2026-12-02-folder-pane.md §3.1, mainwindow_folder.cpp).
    // The one entry point for its root: the dialog, the command line, a
    // forwarded launch, a drop and session restore all come here. The path is
    // QDir::cleanPath'ed, never canonicalised; an empty one closes the folder.
    // A folder that does not exist is kept as the root (§3.5), and the pane
    // then says "Folder not found". show checks View > Folder Pane and shows
    // the pane; false leaves both as they are.
    void setFolderRoot(const QString &path, bool show);
    QString folderRoot() const;  // empty: no folder
    // View > Folder Pane. Checked is the user's intent to see the pane, never
    // the dock's own visibility. setChecked from code neither shows nor hides
    // the dock; only the user's trigger and setFolderRoot(path, true) do.
    QAction *folderPaneAction() const { return m_folderPaneAction; }
    // Command-line and forwarded launches (main.cpp): the last folder becomes
    // the root and is shown; the files open as before, with the options.
    void openLaunchPaths(const QStringList &paths, const OpenOptions &options);
    // Opens path's folder in the file manager (Run > Open Containing Folder
    // passes the current document; the folder pane passes its item).
    void openContainingFolder(const QString &path);

public slots:
    // Encoding operations
    void convertToANSI();
    void convertToUTF8();
    void convertToUTF8BOM();
    void convertToUCS2BE();
    void convertToUCS2LE();

    // Line ending operations
    void convertToWindows();
    void convertToUnix();
    void convertToMac();

    // File operations
    void newFile();
    // A new untitled tab named preferredName when that is a free "Untitled N",
    // otherwise the lowest free "Untitled N" (mainwindow_tabs.cpp), in pane
    // (null: pane 1). File > New (newFile) passes the active view.
    Editor *newUntitledFile(const QString &preferredName = QString(), TabWidget *pane = nullptr);
    // For a restored draft: the window's only tab when that is a pristine
    // untitled one (renamed to preferredName when free), else newUntitledFile.
    Editor *untitledTabForDraft(const QString &preferredName);
    // Returns the editor showing the file (an existing one if it is already
    // open), or null on failure or a cancelled dialog.
    Editor *openFile(const QString &filePath = QString());
    // openFile without the dialog or the error box: a failure returns null
    // and puts the reason in *error. Session restore reports all at once.
    // A new tab goes to pane (null: the active view, as in Notepad++).
    // recent is passed to DocumentManager::openDocument (a preview open skips
    // Open Recent).
    Editor *openFileQuietly(const QString &path, QString *error, TabWidget *pane = nullptr,
                            RecentFilesPolicy recent = RecentFilesPolicy::Record);
    void saveFile();
    void saveFileAs();
    void saveAllFiles();
    bool closeFile(int index = -1);
    bool closeAllFiles();
    void printFile();
    void reloadFromDisk();

    // Indentation
    void increaseIndent();
    void decreaseIndent();

    // Navigation
    void goToLine(int line);

    // Startup, called by main.cpp: sweeps the remote copies a crashed session
    // left in $TMPDIR (unsynced ones kept, synced ones deleted), then restores
    // the drafts and, under the preference, the session files. The sweep runs
    // first so it never removes a copy a restored tab has just opened (spec
    // 2026-12-02-restore-safety-remote-and-feff.md, R1). Returns the sweep's
    // result for reportRemoteLeftovers().
    RemoteFileStore::KeepResult restoreStartupState();
    // Tells the user where kept copies are; nothing for an empty result.
    void reportRemoteLeftovers(const RemoteFileStore::KeepResult &result);
    // Sweep and report in one call (tests invoke it by name).
    void recoverRemoteLeftovers();

    // Encoding: decode the current file's bytes again with a chosen encoding
    void reopenWithEncoding();

    // Folder pane (mainwindow_folder.cpp). A dropped folder becomes the root,
    // a dropped file opens (Editor::dropEvent invokes this by name).
    void openDroppedPath(const QString &path);
    void openFolder();   // File > Open Folder...
    void closeFolder();  // File > Close Folder: tabs are not touched

protected:
    void closeEvent(QCloseEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private slots:
    void onTabChanged(int index);
    void onTabCloseRequested(int index);
    void onDocumentModified(bool modified);
    void onCursorPositionChanged();

    // Edit menu
    void undo();
    void redo();
    void cut();
    void copy();
    void paste();
    void selectAll();

    // Line operations
    void duplicateLine();
    void deleteLine();
    void moveLineUp();
    void moveLineDown();
    void toggleComment();
    // Notepad++ Comment/Uncomment (mainwindow_npp.cpp)
    void singleLineComment();
    void singleLineUncomment();
    void blockComment();
    void blockUncomment();
    void sortLinesAscending();
    void sortLinesDescending();
    void removeDuplicateLines();
    // Line and blank operations on the selected lines or the whole document
    // (mainwindow_npp.cpp). Slots, so tests can reach them by name.
    void removeEmptyLines();
    void removeEmptyLinesWithBlanks();
    void removeConsecutiveDuplicateLines();
    void trimTrailingSpace();
    void trimLeadingWhitespace();
    void trimLeadingAndTrailing();
    void eolToSpace();
    void removeUnnecessaryBlanks();
    void joinLines();
    void splitLines();
    void tabToSpace();
    void spaceToTabAll();
    void spaceToTabLeading();

    // Text case operations
    void toUpperCase();
    void toLowerCase();

    // Search menu
    void find();
    void findNext();
    void findPrevious();
    void replace();
    void goToLineDialog();
    void showIncrementalSearch();
    void onSearchResultActivated(const QString &filePath, int line);
    void onDocumentResultActivated(Document *document, const QString &filePath, int line);
    void onFindAllInCurrent();
    void onFindAllInAllOpen();
    void onFindInFiles();
    void onCountRequested();
    void onIncrementalSearchChanged(const QString &text);

    // View menu
    void toggleWordWrap();
    void toggleLineNumbers();
    void toggleWhitespace();
    void toggleEndOfLine();
    void toggleIndentGuide();
    void toggleWrapSymbol();
    void toggleTerminal();
    void toggleFullScreen();
    void toggleDistractionFree();
    void syncVerticalScroll();
    void syncHorizontalScroll();
    void zoomIn();
    void zoomOut();
    void resetZoom();

    // Help
    void showAbout();
    void showPreferences();
    void showStyleConfigurator();

    // Command palette
    void showCommandPalette();

    // Macro recording
    void startRecordingMacro();
    void stopRecordingMacro();
    void playbackMacro();
    void saveMacro();
    void loadMacro();
    void runMacroMultipleTimes();

    // Recent files
    void openRecentFile();
    void clearRecentFiles();
    void updateRecentFilesMenu();

    // Bookmark operations
    void toggleBookmark();
    void nextBookmark();
    void previousBookmark();
    void clearAllBookmarks();

    // Folding operations
    void foldAll();
    void unfoldAll();
    void toggleFold();
    void foldCurrentLevel();
    void unfoldCurrentLevel();

    // Document/Tab operations
    void closeOtherTabs();
    void closeTabsToRight();
    void closeTabsToLeft();
    void moveToOtherView();
    void previousTab();
    void nextTab();

    // Split view operations
    void splitVertical();
    void splitHorizontal();
    void closeSplit();
    void focusOtherSplit();

    // Column/Selection operations
    void columnEditor();
    void beginEndSelect();

    // Run menu
    void launchInTerminal();
    void openContainingFolder();

    // Window menu
    void updateWindowMenu();

    // View
    void toggleAlwaysOnTop();
    void showSummary();

    // LSP operations
    void gotoDefinition();
    void findReferences();
    void renameSymbol();

    // LLM evaluation
    void evaluateSelection();
    void onEvalResult(const QString &result);
    void onEvalAccepted(const QString &result);
    void onEvalRejected();
    void configureEndpoint();

    // Plugin operations
    void showPluginDialog();

    // Remote file operations
    void openRemoteFile();
    void onRemoteFileSelected(const RemoteConnection::ConnectionInfo &info,
                              const QString &remotePath);

    // Git operations
    void gitCommit();
    void gitBranchSwitch();
    void updateGitBranch();

private:
    void setupUi();
    void setupMenus();
    void setupToolBar();
    void setupStatusBar();
    void setupShortcuts();
    void updateWindowTitle();
    void updateStatusBar();
    void updateMenuState();
    void populateCommandPalette();

    // Notepad++-parity commands (mainwindow_npp*.cpp). Each text command runs
    // a pure TextTransforms function through Editor::applyTextTransform.
    void setupLineOperationsMenu(QMenu *menu);
    void setupNppEditMenus();
    void setupCaseMenu();
    void setupBlankOperationsMenu();
    void setupEolMenu();
    void setupSortMenu(QMenu *menu);
    void setupCommentAndIndentMenus();
    void setupInsertAndClipboardMenus();
    void insertDateTime(bool longFormat);
    enum class PathPart { FullPath, FileName, Directory };
    void copyPathToClipboard(PathPart part);
    void setupNppToolsMenu();
    using CodecFn = std::function<std::optional<QString>(const QString &)>;
    void applyCodec(const QString &command, const CodecFn &fn);
    void showTextHash(const QString &name, CodecTransforms::HashAlgorithm algorithm);
    void showFileHashes(const QString &name, CodecTransforms::HashAlgorithm algorithm);
    void showHashResult(const QString &title, const QString &result);
    void notifyReadOnly(const Editor *editor);
    // The current editor when its text may change; on a read-only view it
    // shows the read-only notice and returns null (D1).
    Editor *writableEditor();

    // Search additions (mainwindow_npp_search.cpp, mainwindow_npp_find.cpp)
    void setupNppSearchMenu();
    void selectAndFind(bool backward);
    bool copyBookmarkedLines();
    void cutBookmarkedLines();
    void pasteToBookmarkedLines();
    void removeBookmarkedLines();
    void removeUnmarkedLines();
    void inverseBookmark();
    void ensureSearchDialog();
    void fillSearchFromSelection();
    std::optional<QVector<QPair<int, int>>> searchScope(Editor *e);
    int replaceAllIn(Editor *e, TransformScope scope);
    void replaceAllInCurrent();
    void replaceAllInAllOpen();
    void markAllFromDialog();
    void connectSearchResults();
    int addFindAllResults(Editor *e, const QVector<QPair<int, int>> &ranges = {});
    Editor *activateDocumentEditor(Document *document);
    void replaceOneFromDialog();
    bool dialogPatternIsValid();
    void findWithDialog(bool reverse);
    void incrementalFind(bool backward, int from = -1);
    void reportFind(bool found, const QString &pattern);
    // Null, with a notification, when the current language has no comments.
    Editor *commentableEditor(bool needBlock);
    QAction *addTransformAction(QMenu *menu, const QString &text, TransformScope scope,
                                const TextTransform &fn,
                                const QKeySequence &shortcut = QKeySequence());
    bool transformCurrent(TransformScope scope, const TextTransform &fn);
    void syncEolMenu(QMenu *menu);

    Editor *createEditor(Document *document);
    int findEditorIndex(Editor *editor) const;
    int findEditorIndex(Document *document) const;
    void updateTabTextForDocument(Document *doc);
    Editor *activateOpenEditor(const QString &path);

    void printDocument(QPrinter *printer, Editor *editor);
    TabWidget *activeTabWidget() const;
    TabWidget *inactiveTabWidget() const;
    void splitView(Qt::Orientation orientation);
    void unsplit();
    void connectTabWidget(TabWidget *tw);
    bool closeTab(TabWidget *tw, int index);
    bool confirmCloseEditor(Editor *editor);
    bool isDocumentShownElsewhere(const Editor *editor) const;
    void onTab2Changed(int index);
    void checkUnsplitNeeded();
    void focusCurrentEditorIn(TabWidget *tw);                // mainwindow_views.cpp
    QString nextUntitledName() const;                        // mainwindow_tabs.cpp
    enum class CloseScope { Others, Left, Right, All };
    bool closeTabsInPane(TabWidget *tw, int anchor, CloseScope scope);  // mainwindow_tabs.cpp
    void connectBulkClose(TabWidget *tw);                    // mainwindow_tabs.cpp
    void setupWindowMenu();                                  // mainwindow_tabs.cpp
    bool isPristineUntitled(const Editor *editor) const;     // mainwindow_tabs.cpp
    Editor *solePristineUntitled() const;                    // mainwindow_tabs.cpp
    bool isUntitledNameFree(const QString &name) const;      // mainwindow_tabs.cpp

    // Save path: every function takes the editor, never the focused one
    bool saveEditor(Editor *editor);
    bool saveEditorAs(Editor *editor);
    bool writeDocument(Editor *editor, const QString &path);
    void finishEditorSave(Editor *editor);
    bool confirmDirectWrite(Document *doc);
    void reportSaveFailure(Document *doc, SaveResult result);
    bool anySaveableModified() const;
    void syncEncodingMenu(bool convertible);
    Editor *convertibleEditor();
    void setupPanelMenuItems();                              // mainwindow_views.cpp
    QString partialViewNotice(const Document *doc) const;   // mainwindow_views.cpp
    QString partialViewReason(const Document *doc) const;
    bool isLargeFileView(const Editor *editor) const;
    void syncPasteActions();
    QString largeFileRefusal(const QString &command) const;

    // Encoding tools (spec D6, D11)
    enum class UnmappableChoice { Cancel, Replace, SaveUtf8 };
    void setupEncodingTools();
    QStringList reopenEncodingNames() const;
    void reopenEditorWithEncoding(Editor *editor, const QString &name);
    Editor *reopenableEditor();
    // Encoding > Character Sets: reopen the file in a legacy code page
    void setupCharacterSetsMenu();
    void showOpenNotices(Document *doc);
    void showReopenNotice(Document *doc);
    UnmappableChoice askUnmappable(Editor *editor, const QString &encoding,
                                   const QList<int> &positions, bool offerUtf8);
    void replaceUnmappable(Editor *editor, const QList<int> &positions);
    void convertEncoding(const QString &name, const QString &label);
    bool resolveEncodeLossy(Editor *editor, const QString &path);
    void noteMixedLineEndings(Document *doc);
    QAction *m_reopenEncodingAction = nullptr;
    bool isConvertible(const Document *doc) const;

    // Reload bar (spec D8). Paths changed on disk whose bar is still owed;
    // a background tab's bar is shown when the tab is activated.
    void onFileExternallyModified(const QString &path);
    void showPendingReloadBar();
    void showReloadBar(Document *doc);
    void onReloadAccepted();
    void onReloadRejected();
    bool reloadEditor(Editor *editor);
    QSet<QString> m_pendingReloads;

    // Split view
    QSplitter *m_splitter = nullptr;
    TabWidget *m_tabWidget2 = nullptr;
    TabWidget *m_lastActiveTabWidget = nullptr;

    TabWidget *m_tabWidget = nullptr;
    StatusBarWidget *m_statusBar = nullptr;
    SearchDialog *m_searchDialog = nullptr;
    SearchResultsPanel *m_searchResultsPanel = nullptr;
    QDockWidget *m_searchResultsDock = nullptr;
    IncrementalSearchBar *m_incrementalSearchBar = nullptr;
    PreferencesDialog *m_preferencesDialog = nullptr;
    CommandPalette *m_commandPalette = nullptr;
    NotificationBar *m_notificationBar = nullptr;

    // Dock widgets
    QDockWidget *m_terminalDock = nullptr;
    TerminalWidget *m_terminal = nullptr;
    DocumentMapWidget *m_documentMap = nullptr;
    QDockWidget *m_documentMapDock = nullptr;
    FunctionListPanel *m_functionList = nullptr;
    QDockWidget *m_functionListDock = nullptr;
    class MarkdownModeController *m_markdownMode = nullptr;

    // Folder pane (mainwindow_folder.cpp)
    void setupFolderPane();
    void setupFolderActions();
    void onFolderPaneTriggered(bool checked);
    QString askForFolder();
    // Preview tabs and reveal (mainwindow_preview.cpp, spec §3.3, §3.4)
    void openFromFolderPane(const QString &path, bool pinned);
    void openPreviewFromFolderPane(const QString &path);
    void openPinnedFromFolderPane(const QString &path);
    void replacePreview(TabWidget *pane, Editor *old, Editor *editor);
    Editor *findOpenEditor(const QString &path) const;
    TabWidget *paneOf(const Editor *editor) const;
    Editor *previewEditorIn(TabWidget *pane) const;
    void markPreviewTab(Editor *editor);
    void pinPreviewTab(Editor *editor);
    void refreshTabOf(Editor *editor);
    void connectPreviewPins(Editor *editor);
    void connectTabPins(TabWidget *tw);
    void revealInFolderPane();
    QString m_pendingFolderOpen;  // the latest click that waits for a running open
    bool m_pendingFolderPinned = false;
    bool m_folderOpenRunning = false;
    QDockWidget *m_folderPaneDock = nullptr;
    FileExplorer *m_folderExplorer = nullptr;
    QAction *m_folderPaneAction = nullptr;
    QAction *m_closeFolderAction = nullptr;

    // Folder pane Stage 2 (spec 2026-12-02-folder-pane-stage2): the pane's
    // file operations (mainwindow_fileops.cpp) and files that disappear
    // outside PrimeEdit (mainwindow_missing.cpp).
    void setupFileOperations();
    void createFromFolderPane(bool folder, const QString &path);
    void renameFromFolderPane(const QString &from, const QString &to);
    void trashFromFolderPane(const QString &path);
    bool confirmTrash(const QString &path, int unsavedCount);
    void followRename(Document *doc, const QString &oldPath);
    void reopenAfterRename(Document *doc, const QString &oldPath);
    void applyTrashTabRule(const QList<QPointer<Document>> &displaced);
    bool closeViewsOf(Document *doc);
    void saveSessionAndDraftsNow();
    bool refuseOutsideRoot(const QString &title, const QString &path);
    void showFileOpError(const QString &title, const QString &message);
    void noteChangedItem(const QString &path, bool expand);
    void openInFileManager(const QString &folder);
    void findInFilesIn(const QString &folder);
    void setupMissingFiles();
    void onFileMissing(const QString &path);
    void showMissingBar(Document *doc);
    void showPendingMissingBar();
    bool answerMissingBar(bool keep);
    void checkOpenDocumentsMissing();
    void noteTabActivated();
    QSet<QString> m_pendingMissing;  // paths whose missing bar is still owed
    QString m_missingBarMessage;     // the missing bar's text while it shows

    // Menus
    QMenu *m_fileMenu = nullptr;
    QMenu *m_editMenu = nullptr;
    QMenu *m_searchMenu = nullptr;
    QMenu *m_viewMenu = nullptr;
    QMenu *m_toolsMenu = nullptr;
    QMenu *m_helpMenu = nullptr;
    QMenu *m_recentFilesMenu = nullptr;
    QMenu *m_encodingMenu = nullptr;
    QMenu *m_languageMenu = nullptr;
    QMenu *m_settingsMenu = nullptr;
    QMenu *m_macroMenu = nullptr;
    QMenu *m_runMenu = nullptr;
    QMenu *m_windowMenu = nullptr;

    // Toolbar
    QToolBar *m_mainToolBar = nullptr;

    // Actions for toolbar
    QAction *m_newAction = nullptr;
    QAction *m_openAction = nullptr;
    QAction *m_saveAction = nullptr;
    QAction *m_saveAsAction = nullptr;
    QAction *m_saveAllAction = nullptr;
    QAction *m_closeAction = nullptr;
    QAction *m_printAction = nullptr;
    QAction *m_cutAction = nullptr;
    QAction *m_copyAction = nullptr;
    QAction *m_pasteAction = nullptr;
    QAction *m_toolbarPasteAction = nullptr;
    QAction *m_undoAction = nullptr;
    QAction *m_redoAction = nullptr;
    QAction *m_findAction = nullptr;
    QAction *m_replaceAction = nullptr;
    QAction *m_findNextAction = nullptr;
    QAction *m_findPrevAction = nullptr;
    QAction *m_zoomInAction = nullptr;
    QAction *m_zoomOutAction = nullptr;
    QAction *m_wordWrapAction = nullptr;
    QAction *m_showWhitespaceAction = nullptr;
    QAction *m_showEOLAction = nullptr;
    QAction *m_showIndentGuideAction = nullptr;
    QAction *m_toggleBookmarkAction = nullptr;
    QAction *m_nextBookmarkAction = nullptr;
    QAction *m_prevBookmarkAction = nullptr;
    QAction *m_clearBookmarksAction = nullptr;
    QAction *m_startRecordingAction = nullptr;
    QAction *m_stopRecordingAction = nullptr;
    QAction *m_playbackAction = nullptr;
    QAction *m_foldAllAction = nullptr;
    QAction *m_unfoldAllAction = nullptr;
    QAction *m_toggleCommentAction = nullptr;
    QAction *m_duplicateLineAction = nullptr;
    QAction *m_deleteLineAction = nullptr;

    // LSP
    LSPBridge *m_lspBridge = nullptr;

    // LLM evaluation
    LLMEvaluator *m_evaluator = nullptr;
    // A child of the evaluated editor, so it dies with that tab: guarded.
    QPointer<EvalResultWidget> m_evalResult;
    // The editor whose selection is being evaluated. A result is shown and
    // accepted only there; it is null once that editor closes.
    QPointer<Editor> m_evalEditor;
    // Cancels the pending request when m_evalEditor is destroyed.
    QMetaObject::Connection m_evalEditorClosed;
    QString m_evalOriginalText;
    // The evaluated range [start, end) and its text, as textInRange gave it:
    // an accepted result replaces that range only while it is unchanged.
    QPair<int, int> m_evalRange;
    QString m_evalRangeText;

    // Git integration
    QLabel *m_gitBranchLabel = nullptr;
    QMenu *m_gitMenu = nullptr;

    // Plugin system
    EditorAPI *m_editorAPI = nullptr;
    PluginDialog *m_pluginDialog = nullptr;
    void initPluginSystem();

    // Remote file tracking: local temp path -> (ConnectionInfo, remotePath)
    struct RemoteFileEntry {
        RemoteConnection::ConnectionInfo connInfo;
        QString remotePath;
        bool reuploadAfter = false;   // saved again while uploading: upload once more
        bool uploadPending = false;
        bool uploadFailed = false;    // the local copy holds data not on the host
        bool tabClosed = false;       // copy kept only for a pending or failed upload
        QPointer<QWidget> uploadErrorBox;
    };
    QMap<QString, RemoteFileEntry> m_remoteFiles;
    // Private directory of the local copies; created on the first remote open
    // and removed, with every copy, when the window is destroyed.
    std::unique_ptr<RemoteFileStore> m_remoteStore;
    void uploadRemoteFile(const QString &localPath);
    // A closed tab's copy: deleted once nothing still needs it.
    void releaseRemoteFile(const QString &localPath);
    void startRemoteUpload(const QString &localPath);
    void onRemoteUploadFinished(const QString &localPath, const QString &error);
    void markRemoteDocumentUnsaved(const QString &localPath);
    void markRemoteDocumentUploaded(const QString &localPath);
    void showRemoteUploadError(const QString &localPath, const QString &error);
    void retryRemoteUpload(const QString &localPath);
    // Quit: waits for running uploads, then asks about any the host lacks.
    // False cancels the quit. Never deletes a copy whose upload did not succeed.
    enum class RemoteQuitChoice { Retry, Keep, Cancel };
    bool settleRemoteFilesBeforeQuit();
    void waitForRemoteUploads(int timeoutMs);
    QStringList unsyncedRemoteFiles() const;
    RemoteQuitChoice askAboutUnsyncedRemoteFiles(const QStringList &localPaths);
    void keepUnsyncedRemoteCopies();
    QString remoteTarget(const RemoteFileEntry &entry) const;

    // State
    bool m_closingAll = false;
    bool m_distractionFree = false;

    // Session autosave (spec P1.10): created in the constructor, started only
    // by setSessionAutosaveEnabled(true).
    void setupSessionAutosave();
    QTimer *m_sessionAutosaveTimer = nullptr;
    static int s_sessionAutosaveIntervalMs;

    // Draft-cache backup every 30 s (spec P1.11 3.2, 3.3): objectName
    // "draftBackupTimer", started and stopped with the session autosave.
    void backupDrafts();
    bool confirmQuitWithoutDrafts();
    QTimer *m_draftBackupTimer = nullptr;
    bool m_draftCacheFailing = false;

    // Notepad++ commands wired in W2 (mainwindow_npp_view.cpp). Show Wrap
    // Symbol and sync scrolling are window state held by their actions, not
    // persisted.
    void setupShowSymbolActions();
    void setupFoldActions();
    void setupSyncScrollActions();
    void setupCloseMultipleMenu();
    void prepareNppViewState(Editor *editor);
    void applyWrapSymbol(Editor *editor) const;
    void mirrorScroll(Editor *source);
    Editor *otherPaneEditor(const Editor *editor) const;
    void syncScrollActionsToSplit();
    void resetBeginEndSelect();
    QString referenceLineText(const QString &path, int line, QHash<QString, QStringList> *diskLines) const;
    QAction *m_wrapSymbolAction = nullptr;
    QAction *m_syncVScrollAction = nullptr;
    QAction *m_syncHScrollAction = nullptr;
    bool m_mirroringScroll = false;  // a mirrored scroll must not echo back
    QList<QAction *> m_foldActions;  // Fold All ... Toggle Current Fold
    QPointer<Editor> m_beginSelectEditor;
    int m_beginSelectAnchor = -1;
    QMetaObject::Connection m_beginSelectReset;
    QString m_referencesSymbol;
};

#endif // MAINWINDOW_H
