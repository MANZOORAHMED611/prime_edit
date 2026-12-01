#include "lspbridge.h"
#include "mainwindow.h"
#include "editor.h"
#include "completionpopup.h"
#include "core/document.h"
#include "core/lspmanager.h"
#include "core/lspclient.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonObject>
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

// The UTF-16 offset of an LSP position in text. Lines end at CRLF, LF or CR,
// as in LSP. A character past its line's end means the line's end and a line
// past the last means the end of the text, as the spec says for positions.
int lspOffset(const QString &text, const QVector<int> &lineStarts, int line, int character)
{
    if (line < 0 || line >= lineStarts.size()) return line < 0 ? 0 : int(text.size());
    int lineEnd = line + 1 < lineStarts.size() ? lineStarts[line + 1] : int(text.size());
    while (lineEnd > lineStarts[line]
           && (text[lineEnd - 1] == QLatin1Char('\n') || text[lineEnd - 1] == QLatin1Char('\r')))
        --lineEnd;
    return lineStarts[line] + qBound(0, character, lineEnd - lineStarts[line]);
}

QVector<int> lspLineStarts(const QString &text)
{
    QVector<int> starts{0};
    for (int i = 0; i < text.size(); ++i) {
        if (text[i] == QLatin1Char('\r') && i + 1 < text.size() && text[i + 1] == QLatin1Char('\n'))
            ++i;
        if (text[i] == QLatin1Char('\n') || text[i] == QLatin1Char('\r'))
            starts.append(i + 1);
    }
    return starts;
}

// The edits as replacements in ascending order, for Editor::replaceMatches.
// The sort is stable, so inserts at one position keep the server's order.
// False when two edits overlap, which the spec forbids.
bool toReplacements(const QString &text, const QVector<LspTextEdit> &edits,
                    QVector<SearchEngine::Replacement> *out)
{
    const QVector<int> starts = lspLineStarts(text);
    out->clear();
    for (const LspTextEdit &e : edits) {
        const int from = lspOffset(text, starts, e.startLine, e.startChar);
        const int to = qMax(from, lspOffset(text, starts, e.endLine, e.endChar));
        out->append(SearchEngine::Replacement{from, to - from, e.newText});
    }
    std::stable_sort(out->begin(), out->end(), [](const auto &a, const auto &b) { return a.start < b.start; });
    for (int i = 1; i < out->size(); ++i)
        if ((*out)[i - 1].start + (*out)[i - 1].length > (*out)[i].start)
            return false;
    return true;
}

bool cannotEdit(const Editor *editor)
{
    const Document *doc = editor->document();
    return editor->isReadOnly() || !doc || doc->isReadOnly() || doc->isPartialView();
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
    // A slot, not a lambda, so UniqueConnection holds: one per client.
    connect(client, &LSPClient::renameResult, this, &LSPBridge::onRenameResult, Qt::UniqueConnection);

    auto connectWhenReady = [this, editor, client]() {
        QString uri = fileUri(editor);
        if (uri.isEmpty()) return;
        if (!client->openDocument(editor->document(), uri, languageId(editor))) return;
        trackDocument(editor->document(), client);
        connect(editor, &Editor::textChanged, &m_changeTimer,
                QOverload<>::of(&QTimer::start), Qt::UniqueConnection);
        connectResults(client, editor, m_mainWindow);
    };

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

Editor *LSPBridge::editorForPath(const QString &path) const
{
    for (Editor *editor : m_mainWindow->allEditors())
        if (editor->document() && editor->document()->filePath() == path)
            return editor;
    return nullptr;
}

// One editor per document edit. A file that is not open is opened in a tab:
// the edit then lands in a buffer the user can review, undo or discard, and
// nothing is written to disk behind their back (as VS Code leaves a rename's
// unopened files modified and unsaved). Nothing is applied unless every
// target can take its edits, so a rename is never half done.
bool LSPBridge::resolveEditTargets(const QVector<LspDocumentEdit> &edits, const LSPClient *client,
                                   QVector<Editor *> *targets, QString *error)
{
    for (const LspDocumentEdit &edit : edits) {
        const QString path = LSPClient::pathFromUri(edit.uri);
        Editor *editor = path.isEmpty() ? nullptr : editorForPath(path);
        if (!editor && !path.isEmpty() && QFileInfo(path).isFile())
            editor = m_mainWindow->openFile(path);
        if (!editor) {
            *error = tr("%1 could not be opened.").arg(path.isEmpty() ? edit.uri : path);
            return false;
        }
        if (cannotEdit(editor)) {
            *error = tr("'%1' is read-only.").arg(editor->document()->displayName());
            return false;
        }
        if (edit.version >= 0 && client->documentVersion(edit.uri) >= 0
            && (edit.version != client->documentVersion(edit.uri) || client->hasUnsentChanges(edit.uri))) {
            *error = tr("'%1' changed after the rename was requested.").arg(editor->document()->displayName());
            return false;
        }
        targets->append(editor);
    }
    return true;
}

// Each document's edits are one undo step (Editor::replaceMatches). All are
// converted and checked before the first is applied. Returns the edit count.
int LSPBridge::applyWorkspaceEdit(const QVector<LspDocumentEdit> &edits, const QVector<Editor *> &targets,
                                  QString *error)
{
    QVector<QVector<SearchEngine::Replacement>> replacements(edits.size());
    for (int i = 0; i < edits.size(); ++i) {
        if (!toReplacements(targets[i]->rawText(), edits[i].edits, &replacements[i])) {
            *error = tr("the server sent overlapping edits for '%1'.").arg(targets[i]->document()->displayName());
            return -1;
        }
    }
    int applied = 0;
    for (int i = 0; i < edits.size(); ++i) {
        const QVector<SearchEngine::Replacement> &list = replacements[i];
        applied += targets[i]->replaceMatches(TransformScope::Document,
                                              [&list](const QString &, int, int) { return list; });
    }
    return applied;
}

void LSPBridge::onRenameResult(const QJsonObject &workspaceEdit)
{
    const LSPClient *client = qobject_cast<const LSPClient *>(sender());
    QVector<LspDocumentEdit> edits;
    QVector<Editor *> targets;
    QString error;
    Editor *current = m_mainWindow->currentEditor();
    const QString currentPath = current && current->document() ? current->document()->filePath() : QString();
    bool ok = client && LSPClient::parseWorkspaceEdit(workspaceEdit, &edits, &error)
              && resolveEditTargets(edits, client, &targets, &error);
    const int applied = ok ? applyWorkspaceEdit(edits, targets, &error) : -1;
    if (!currentPath.isEmpty())
        m_mainWindow->openFile(currentPath);  // back to the tab the rename started in
    if (applied < 0) {
        m_mainWindow->showNotification(tr("Rename Symbol was not applied: %1").arg(error));
        return;
    }
    m_mainWindow->showNotification(edits.isEmpty() ? tr("Rename Symbol: the server made no changes.")
                                                   : tr("Rename Symbol: %n change(s) in %1 file(s); "
                                                        "nothing was saved.", nullptr, applied)
                                                         .arg(edits.size()));
}
