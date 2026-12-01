#include "lspbridge.h"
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
#include <QSet>

namespace {

QString editorUri(Editor *editor)
{
    if (!editor || !editor->document()) return QString();
    QString path = editor->document()->filePath();
    if (path.isEmpty()) return QString();
    return LSPClient::uriFromPath(path);
}

// The client's results for one editor: diagnostics, hover, definition and
// completion. Called once per opened editor, so each connection is made once
// per editor and dies with it. No Qt::UniqueConnection: from Qt 6.3 it is
// refused for a lambda and the connection is never made (Qt 6.2 ignored it).
// Hover, definition and completion results carry no URI, so every editor on
// the client hears each one; only the current editor, which asked, acts on it.
// Diagnostics carry their URI and are filtered by it instead.
void connectResults(LSPClient *client, Editor *editor, MainWindow *window)
{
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
            QToolTip::showText(QCursor::pos(), content, editor);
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
    connect(&LSPManager::instance(), &LSPManager::serverDisconnected, this,
            [this](const QString &, const QString &message) { m_mainWindow->showNotification(message); });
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
    QString lang = editor->document()->language();
    return LSPManager::instance().clientForLanguage(lang);
}

// Spec 3.8.1: the client tracks the document from didOpen on, and a LargeFile
// document gets no server at all. Any edit restarts the debounce. An untitled
// document has no path and so no project, and a file outside a project gets no
// server whose language needs one (owner decision, 2026-11-29).
void LSPBridge::onEditorOpened(Editor *editor)
{
    if (!editor || !editor->document() || editor->document()->isPartialView()) return;
    const QString path = editor->document()->filePath();
    if (path.isEmpty()) return;

    QString lang = editor->document()->language();
    if (!LSPManager::instance().hasServerForLanguage(lang)) return;
    if (!insideProject(path, LSPManager::instance().projectMarkers(lang))) return;

    LSPManager::instance().startServer(lang, rootPath());

    LSPClient *client = LSPManager::instance().clientForLanguage(lang);
    if (!client) return;

    auto connectWhenReady = [this, editor, client]() {
        QString uri = fileUri(editor);
        if (uri.isEmpty()) return;
        if (!client->openDocument(editor->document(), uri, languageId(editor))) return;
        connect(editor, &Editor::textChanged, &m_changeTimer,
                QOverload<>::of(&QTimer::start), Qt::UniqueConnection);
        connectResults(client, editor, m_mainWindow);
    };

    if (client->isInitialized()) {
        connectWhenReady();
    } else {
        connect(client, &LSPClient::initialized,
                this, connectWhenReady, Qt::SingleShotConnection);
    }

    m_activeEditor = editor;
}

void LSPBridge::onEditorClosed(Editor *editor)
{
    LSPClient *client = clientForEditor(editor);
    if (!client) return;

    QString uri = fileUri(editor);
    if (!uri.isEmpty()) {
        client->didClose(uri);
    }
}

void LSPBridge::onEditorChanged(Editor *editor)
{
    m_activeEditor = editor;
    m_changeTimer.start();
}

void LSPBridge::onEditorSaved(Editor *editor)
{
    LSPClient *client = clientForEditor(editor);
    if (!client) return;

    QString uri = fileUri(editor);
    if (!uri.isEmpty()) {
        client->didSave(uri);
    }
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
