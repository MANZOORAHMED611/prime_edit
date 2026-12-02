#include "lspbridge.h"
#include "ui/untrustedtext.h"
#include "mainwindow.h"
#include "editor.h"
#include "completionpopup.h"
#include "core/document.h"
#include "core/lspmanager.h"
#include "core/lspclient.h"

#include <QDir>
#include <QFileInfo>
#include <QToolTip>
#include <QCursor>
#include <QMetaMethod>
#include <QSet>

namespace {

QString editorUri(Editor *editor)
{
    if (!editor || !editor->document()) return QString();
    QString path = editor->document()->filePath();
    if (path.isEmpty()) return QString();
    return LSPClient::uriFromPath(path);
}

// Drops the editor's result handlers on this client, so connectResults can
// run again for the same pair (a language toggled away and back, a Save As)
// without each result being handled once more per reconnect.
void disconnectResults(LSPClient *client, Editor *editor)
{
    for (const QMetaMethod &signal : {QMetaMethod::fromSignal(&LSPClient::diagnosticsPublished),
                                      QMetaMethod::fromSignal(&LSPClient::hoverResult),
                                      QMetaMethod::fromSignal(&LSPClient::definitionResult),
                                      QMetaMethod::fromSignal(&LSPClient::referencesResult),
                                      QMetaMethod::fromSignal(&LSPClient::completionResult)})
        QObject::disconnect(client, signal, editor, QMetaMethod());
}

// The client's results for one editor: diagnostics, hover, definition,
// references and completion. Each attach replaces the editor's previous
// handlers on the client (disconnectResults), and they die with the editor.
// No Qt::UniqueConnection: from Qt 6.3 it is refused for a lambda and the
// connection is never made (Qt 6.2 ignored it). Hover, definition, references
// and completion results do not name the document that asked, so every editor
// on the client hears each one; only the current editor, which asked, acts.
// Diagnostics carry their URI and are filtered by it instead.
void connectResults(LSPClient *client, Editor *editor, MainWindow *window)
{
    disconnectResults(client, editor);
    QObject::connect(client, &LSPClient::diagnosticsPublished,
            editor, [editor](const QString &diagUri,
                             const QVector<Diagnostic> &diagnostics) {
        // Compared as paths: a server may encode the same file differently.
        if (editor->document() && !editor->document()->filePath().isEmpty()
            && LSPClient::pathFromUri(diagUri) == editor->document()->filePath()) {
            editor->setDiagnostics(diagnostics);
        }
    });

    QObject::connect(client, &LSPClient::hoverResult,
            editor, [editor, window](const QString &content) {
        if (window->currentEditor() != editor) return;
        if (!content.isEmpty()) {
            // Server text, shown as the plain text it was before (untrustedtext.h).
            QToolTip::showText(QCursor::pos(), UntrustedText::toolTip(content), editor);
        }
    });

    QObject::connect(client, &LSPClient::definitionResult,
            editor, [editor, window](const Location &location) {
        if (window->currentEditor() != editor) return;
        const QString path = LSPClient::pathFromUri(location.uri);
        if (path.isEmpty()) return;
        window->openFile(path);
        Editor *e = window->currentEditor();
        if (e) e->goToLine(location.line + 1);
    });

    QObject::connect(client, &LSPClient::referencesResult,
            editor, [editor, window](const QVector<Location> &locations) {
        if (window->currentEditor() == editor) window->showReferenceResults(locations);
    });

    QObject::connect(client, &LSPClient::completionResult,
            editor, [editor, window](const QVector<CompletionItem> &items) {
        if (window->currentEditor() != editor) return;
        if (!items.isEmpty()) {
            editor->showLSPCompletions(items);
        }
    });
}

// A cap past any real path depth: cdUp stops at the root first.
constexpr int kMaxProjectDepth = 128;

// True when one of the markers is a file in the file's directory or a parent,
// up to the root, as clangd looks for its compile database. No markers: true.
bool insideProject(const QString &filePath, const QStringList &markers)
{
    if (markers.isEmpty()) return true;
    QDir dir = QFileInfo(filePath).absoluteDir();
    for (int depth = 0; depth < kMaxProjectDepth; ++depth) {
        for (const QString &marker : markers) {
            if (QFileInfo(dir.filePath(marker)).isFile()) return true;
        }
        if (!dir.cdUp()) return false;
    }
    return false;
}

} // namespace

LSPBridge::LSPBridge(MainWindow *mainWindow, QObject *parent)
    : QObject(parent), m_mainWindow(mainWindow)
{
    m_changeTimer.setSingleShot(true);
    m_changeTimer.setInterval(300);
    connect(&m_changeTimer, &QTimer::timeout,
            this, &LSPBridge::onTextChanged);
    // Neither notice replaces one that asks the user something.
    connect(&LSPManager::instance(), &LSPManager::serverDisconnected, this,
            [this](const QString &, const QString &message) { m_mainWindow->showNotificationWhenFree(message); });
    // Every open of a file of the language starts a failed server again; the
    // user is told once per server command per session.
    connect(&LSPManager::instance(), &LSPManager::serverInitializeFailed, this,
            [this](const QString &, const QString &command, const QString &message) {
        if (m_reportedInitFailures.contains(command)) return;
        m_reportedInitFailures.insert(command);
        m_mainWindow->showNotificationWhenFree(message);
    });
    connect(&LSPManager::instance(), &LSPManager::serverStarted, this, &LSPBridge::onServerStarted);
}

QString LSPBridge::fileUri(Editor *editor) const
{
    return editorUri(editor);
}

QString LSPBridge::languageId(Editor *editor) const
{
    if (!editor || !editor->document()) return QString();
    QString lang = editor->document()->language().toLower();
    if (lang == "c++" || lang == "cpp") return QStringLiteral("cpp");
    if (lang == "c") return QStringLiteral("c");
    if (lang == "javascript") return QStringLiteral("javascript");
    if (lang == "typescript") return QStringLiteral("typescript");
    if (lang == "python") return QStringLiteral("python");
    if (lang == "rust") return QStringLiteral("rust");
    if (lang == "go") return QStringLiteral("go");
    if (lang == "java") return QStringLiteral("java");
    return lang;
}

QString LSPBridge::rootPath() const
{
    if (m_activeEditor && m_activeEditor->document()
        && !m_activeEditor->document()->filePath().isEmpty()) {
        return QFileInfo(m_activeEditor->document()->filePath())
            .absolutePath();
    }
    return QDir::homePath();
}

LSPClient *LSPBridge::clientForEditor(Editor *editor)
{
    if (!editor || !editor->document()) return nullptr;
    return LSPManager::instance().clientForDocument(editor->document()->language(),
                                                    editor->document()->filePath());
}

// Spec 3.8.1: the client tracks the document from didOpen on, and a LargeFile
// document gets no server at all. Any edit restarts the debounce. An untitled
// document has no path and so no project, and a file outside a project gets no
// server whose language needs one (owner decision, 2026-11-29). A server that
// can run project code waits for the user to trust the project (D3).
void LSPBridge::onEditorOpened(Editor *editor)
{
    if (!editor || !editor->document() || editor->document()->isPartialView()) return;
    const QString path = editor->document()->filePath();
    if (path.isEmpty()) return;
    // A slot, so UniqueConnection holds: once per document.
    connect(editor->document(), &Document::languageChanged, this, &LSPBridge::onDocumentLanguageChanged,
            Qt::UniqueConnection);

    QString lang = editor->document()->language();
    if (!LSPManager::instance().hasServerForLanguage(lang)) return;
    if (!insideProject(path, LSPManager::instance().projectMarkers(lang))) return;
    if (!serverAllowedOrAsk(editor->document())) return;  // asked; the answer reopens it

    // A server that runs project code is rooted at the document's own trusted
    // project (gate B1), never at the current tab's folder.
    LSPManager::instance().startServerForDocument(lang, path, rootPath());

    LSPClient *client = LSPManager::instance().clientForDocument(lang, path);
    if (!client) return;
    listenTo(client);

    auto connectWhenReady = [this, editor, client]() { attachEditor(editor, client); };

    // The editor is the context: closed before the server is ready, it is
    // never touched.
    if (client->isInitialized()) {
        connectWhenReady();
    } else {
        connect(client, &LSPClient::initialized,
                editor, connectWhenReady, Qt::SingleShotConnection);
    }

    m_activeEditor = editor;
}

// The client's rename, applyEdit and lifetime signals. Slots, not lambdas,
// so UniqueConnection holds: one connection per client.
void LSPBridge::listenTo(LSPClient *client)
{
    connect(client, &LSPClient::renameResult, this, &LSPBridge::onRenameResult, Qt::UniqueConnection);
    connect(client, &LSPClient::renameFailed, this, &LSPBridge::onRenameFailed, Qt::UniqueConnection);
    connect(client, &LSPClient::renameRequested, this, &LSPBridge::onRenameRequested, Qt::UniqueConnection);
    connect(client, &LSPClient::applyEditRequested, this, &LSPBridge::onApplyEditRequested, Qt::UniqueConnection);
    connect(client, &LSPClient::disconnected, this, &LSPBridge::onClientDisconnected, Qt::UniqueConnection);
    connect(client, &QObject::destroyed, this, &LSPBridge::onClientDestroyed, Qt::UniqueConnection);
}

// Opens the editor's document on its language's client and routes its
// results there, once: an editor already attached to it is left alone.
void LSPBridge::attachEditor(Editor *editor, LSPClient *client)
{
    Document *doc = editor->document();
    // A language changed while the server started: that server is not its own.
    if (!doc || m_documentClients.value(doc) == client || clientForEditor(editor) != client) return;
    const QString uri = fileUri(editor);
    if (uri.isEmpty() || !client->openDocument(doc, uri, languageId(editor))) return;
    trackDocument(doc, client);
    connect(editor, &Editor::textChanged, &m_changeTimer,
            QOverload<>::of(&QTimer::start), Qt::UniqueConnection);
    connectResults(client, editor, m_mainWindow);
}

// A server for this language is ready: every open editor that qualifies and
// whose own server (per language, or per project) is ready gets it, so a
// server started again after its predecessor exited or was dropped hears of
// the documents opened before.
void LSPBridge::onServerStarted(const QString &language)
{
    for (Editor *editor : m_mainWindow->allEditors()) {
        const Document *doc = editor->document();
        if (!doc || doc->isPartialView() || doc->filePath().isEmpty() || doc->language().toLower() != language)
            continue;
        LSPClient *client = clientForEditor(editor);
        if (client && client->isInitialized()
            && insideProject(doc->filePath(), LSPManager::instance().projectMarkers(doc->language()))
            && serverAllowed(doc))
            attachEditor(editor, client);
    }
}

// The client a document was opened on, which a Save As that changed its
// language no longer names. Forgotten when the Document is deleted, so a new
// Document at the same address never inherits it.
void LSPBridge::trackDocument(Document *doc, LSPClient *client)
{
    if (!m_documentClients.contains(doc))
        connect(doc, &QObject::destroyed, this, [this, doc] { m_documentClients.remove(doc); });
    m_documentClients.insert(doc, client);
}

// MainWindow calls this when the document's last view closes: didClose goes
// out now rather than when the Document is deleted later.
void LSPBridge::onEditorClosed(Editor *editor)
{
    if (!editor || !editor->document()) return;
    if (LSPClient *client = m_documentClients.take(editor->document()))
        client->closeDocument(editor->document());
}

void LSPBridge::onEditorChanged(Editor *editor)
{
    m_activeEditor = editor;
    m_changeTimer.start();
}

// After a save that wrote the file. The same client gets didSave (reopening
// the document first if Save As changed its path). A Save As that changed the
// language, or gave an untitled document its first path, opens it afresh.
void LSPBridge::onEditorSaved(Editor *editor)
{
    if (!editor || !editor->document()) return;
    Document *doc = editor->document();
    LSPClient *client = m_documentClients.value(doc);
    if (client && client == clientForEditor(editor)) {
        client->saveDocument(doc, fileUri(editor), languageId(editor));
        return;
    }
    if (client) {
        client->closeDocument(doc);
        m_documentClients.remove(doc);
    } else if (LSPClient *starting = clientForEditor(editor);
               starting && starting->isRunning() && !starting->isInitialized()) {
        return;  // its open is queued for initialized and reads the path then
    }
    onEditorOpened(editor);
}

// The Language menu (or auto-detect, -l, Save As) changed a document's
// language: it leaves the old language's server (didClose) and opens on the
// new one's, if any, as Save As does. The same server: nothing to do.
void LSPBridge::onDocumentLanguageChanged()
{
    auto *doc = qobject_cast<Document *>(sender());
    Editor *editor = nullptr;
    for (Editor *e : m_mainWindow->allEditors())
        if (e->document() == doc) editor = e;
    if (!editor) return;
    LSPClient *client = m_documentClients.value(doc);
    if (client && client == clientForEditor(editor)) return;
    if (client) {
        client->closeDocument(doc);
        m_documentClients.remove(doc);
    }
    onEditorOpened(editor);
}

// The debounce fired: flush every tracked document, not only the active
// editor's, because one command can edit background documents too (a
// replace-all across open documents, npp-qw1). Each client also flushes
// before every request it sends.
void LSPBridge::onTextChanged()
{
    QSet<LSPClient *> clients;
    for (Editor *editor : m_mainWindow->allEditors()) {
        if (LSPClient *client = clientForEditor(editor))
            clients.insert(client);
    }
    for (LSPClient *client : clients)
        client->flushChanges();
}
