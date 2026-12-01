// LSPBridge, Rename Symbol and workspace/applyEdit: applying a server's
// WorkspaceEdit to the open documents. Split from lspbridge.cpp to keep each
// file under 500 lines.
//
// Order: every check runs before anything changes (plan), then files that are
// not open are opened (open), then each document's edits are converted and
// applied as one undo step (apply). A refused rename changes nothing and,
// unless a file fails to open, opens no tab.
#include "lspbridge.h"
#include "mainwindow.h"
#include "editor.h"
#include "core/document.h"
#include "core/lspclient.h"
#include "core/textbuffer.h"

#include <QFileInfo>

#include <algorithm>
#include <iterator>

namespace {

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

// The same check on positions alone, so it can run before a file is opened.
bool rangesOverlap(QVector<LspTextEdit> edits)
{
    auto before = [](int l1, int c1, int l2, int c2) { return l1 < l2 || (l1 == l2 && c1 < c2); };
    std::stable_sort(edits.begin(), edits.end(), [&](const LspTextEdit &a, const LspTextEdit &b) {
        return before(a.startLine, a.startChar, b.startLine, b.startChar);
    });
    for (int i = 1; i < edits.size(); ++i)
        if (before(edits[i].startLine, edits[i].startChar, edits[i - 1].endLine, edits[i - 1].endChar))
            return true;
    return false;
}

bool cannotEdit(const Editor *editor)
{
    const Document *doc = editor->document();
    return editor->isReadOnly() || !doc || doc->isReadOnly() || doc->isPartialView();
}

QString fileName(const QString &path)
{
    return QFileInfo(path).fileName();
}

} // namespace

Editor *LSPBridge::editorForPath(const QString &path) const
{
    for (Editor *editor : m_mainWindow->allEditors())
        if (editor->document() && editor->document()->filePath() == path)
            return editor;
    return nullptr;
}

// The open document at path was edited after the request was sent: its
// buffer was replaced (a reload) or its change count moved. A document opened
// since then counts as changed when it is modified. Not open: unchanged.
bool LSPBridge::changedSinceRequest(const RenameSnapshot &snapshot, const QString &path) const
{
    const Editor *editor = editorForPath(path);
    const Document *doc = editor ? editor->document() : nullptr;
    if (!doc) return false;
    const auto it = snapshot.find(path);
    if (it == snapshot.end()) return doc->isModified();
    return it->buffer != doc->buffer() || !doc->buffer() || it->changes != doc->buffer()->changeCount();
}

void LSPBridge::onRenameRequested(int requestId)
{
    RenameSnapshot snapshot;
    for (Editor *editor : m_mainWindow->allEditors()) {
        Document *doc = editor->document();
        if (doc && !doc->filePath().isEmpty() && doc->buffer())
            snapshot.insert(doc->filePath(), DocumentGeneration{doc->buffer(), doc->buffer()->changeCount()});
    }
    m_renameSnapshots.insert({sender(), requestId}, snapshot);
}

// One target per file, found by its decoded path, so two spellings of one
// URI are one target. Unversioned (changes) lists for one file are computed
// against the same text and merge; documentChanges entries apply in
// sequence, so a second one for a file is refused rather than misapplied.
bool LSPBridge::addRenameTarget(const LspDocumentEdit &edit, RenameRequest *request, QString *error)
{
    QVector<RenameTarget> *targets = &request->targets;
    const QString path = LSPClient::pathFromUri(edit.uri);
    if (path.isEmpty()) {
        *error = tr("%1 is not a local file.").arg(edit.uri);
        return false;
    }
    for (RenameTarget &target : *targets) {
        if (target.path != path) continue;
        if (edit.sequential) {
            *error = tr("the server listed '%1' twice.").arg(fileName(path));
            return false;
        }
        target.edits += edit.edits;
        return true;
    }
    const int version = request->client->versionForPath(path);
    if (changedSinceRequest(request->snapshot, path)
        || (edit.version >= 0 && version >= 0 && edit.version != version)) {
        *error = tr("'%1' changed after the server computed the edit.").arg(fileName(path));
        return false;
    }
    targets->append(RenameTarget{path, editorForPath(path), edit.edits});
    return true;
}

// Every check that needs no file opened: the edit's shape, staleness, and
// whether each file can be edited.
bool LSPBridge::planRename(const QVector<LspDocumentEdit> &edits, RenameRequest *request, QString *error)
{
    for (const LspDocumentEdit &edit : edits)
        if (!addRenameTarget(edit, request, error)) return false;
    for (const RenameTarget &target : request->targets) {
        const bool readOnly = target.editor ? cannotEdit(target.editor)
                                            : !QFileInfo(target.path).isWritable();
        if (!target.editor && !QFileInfo(target.path).isFile()) {
            *error = tr("%1 could not be opened.").arg(target.path);
            return false;
        }
        if (readOnly) {
            *error = tr("'%1' is read-only.").arg(fileName(target.path));
            return false;
        }
        if (rangesOverlap(target.edits)) {
            *error = tr("the server sent overlapping edits for '%1'.").arg(fileName(target.path));
            return false;
        }
    }
    return true;
}

// A file that is not open is opened in a tab: the edit then lands in a
// buffer the user can review, undo or discard, and nothing is written to
// disk behind their back (as VS Code leaves a rename's unopened files
// modified and unsaved).
bool LSPBridge::openRenameTargets(QVector<RenameTarget> *targets, QString *error)
{
    for (RenameTarget &target : *targets) {
        if (!target.editor) target.editor = m_mainWindow->openFile(target.path);
        if (!target.editor || cannotEdit(target.editor)) {
            *error = tr("'%1' could not be opened for editing.").arg(fileName(target.path));
            return false;
        }
    }
    return true;
}

// Each document's edits are one undo step (Editor::replaceMatches). All are
// converted before the first is applied. Returns the edit count, or -1.
int LSPBridge::applyRenameTargets(const QVector<RenameTarget> &targets, QString *error)
{
    QVector<QVector<SearchEngine::Replacement>> replacements(targets.size());
    for (int i = 0; i < targets.size(); ++i) {
        if (!toReplacements(targets[i].editor->rawText(), targets[i].edits, &replacements[i])) {
            *error = tr("the server sent overlapping edits for '%1'.").arg(fileName(targets[i].path));
            return -1;
        }
    }
    int applied = 0;
    for (int i = 0; i < targets.size(); ++i) {
        const QVector<SearchEngine::Replacement> &list = replacements[i];
        applied += targets[i].editor->replaceMatches(TransformScope::Document,
                                                     [&list](const QString &, int, int) { return list; });
    }
    return applied;
}

int LSPBridge::applyWorkspaceEdit(const QJsonObject &workspaceEdit, RenameRequest *request, QString *error)
{
    Editor *current = m_mainWindow->currentEditor();
    const QString currentPath = current && current->document() ? current->document()->filePath() : QString();
    QVector<LspDocumentEdit> edits;
    const bool ok = LSPClient::parseWorkspaceEdit(workspaceEdit, &edits, error)
                    && planRename(edits, request, error) && openRenameTargets(&request->targets, error);
    const int applied = ok ? applyRenameTargets(request->targets, error) : -1;
    if (!currentPath.isEmpty() && m_mainWindow->currentEditor() != current)
        m_mainWindow->openFile(currentPath);
    return applied;
}

// An answer with no recorded request (sent before this bridge listened) is
// refused: nothing says what changed since.
void LSPBridge::onRenameResult(const QJsonObject &workspaceEdit, int requestId)
{
    RenameRequest request;
    // The client is emitting, so it is alive and the cast is sound.
    request.client = qobject_cast<const LSPClient *>(sender());
    const auto key = qMakePair(static_cast<const QObject *>(sender()), requestId);
    const bool recorded = m_renameSnapshots.contains(key);
    request.snapshot = m_renameSnapshots.take(key);
    QString error = tr("the request it answers was not recorded.");
    const int applied = request.client && recorded ? applyWorkspaceEdit(workspaceEdit, &request, &error) : -1;
    if (applied < 0) {
        m_mainWindow->showNotification(tr("Rename Symbol was not applied: %1").arg(error));
        return;
    }
    const int files = int(request.targets.size());
    m_mainWindow->showNotification(files == 0 ? tr("Rename Symbol: the server made no changes.")
                                              : tr("Rename Symbol: %n change(s) in %1 file(s); "
                                                   "nothing was saved.", nullptr, applied)
                                                    .arg(files));
}

// What the server's applyEdit was computed against: the documents it tracks
// as last sent, any other open document as on disk. A tracked document with
// edits not yet sent, or another one modified, counts as changed.
LSPBridge::RenameSnapshot LSPBridge::applyEditSnapshot(const LSPClient *client) const
{
    RenameSnapshot snapshot;
    for (Editor *editor : m_mainWindow->allEditors()) {
        Document *doc = editor->document();
        if (!doc || doc->filePath().isEmpty() || !doc->buffer()) continue;
        const LspChangeTracker *tracker = client->trackerFor(doc);
        const bool seen = tracker ? !tracker->hasPending() : !doc->isModified();
        snapshot.insert(doc->filePath(), seen ? DocumentGeneration{doc->buffer(), doc->buffer()->changeCount()}
                                              : DocumentGeneration{});
    }
    return snapshot;
}

// workspace/applyEdit (code actions, refactorings): the Rename Symbol path,
// with the same checks, all or nothing, and the reply the server waits for.
void LSPBridge::onApplyEditRequested(const QJsonValue &id, const QJsonObject &workspaceEdit)
{
    auto *client = qobject_cast<LSPClient *>(sender());
    if (!client) return;
    RenameRequest request;
    request.client = client;
    request.snapshot = applyEditSnapshot(client);
    QString error;
    const int applied = applyWorkspaceEdit(workspaceEdit, &request, &error);
    client->replyToApplyEdit(id, applied >= 0, error);
    if (applied < 0)
        m_mainWindow->showNotification(tr("A language server's edit was not applied: %1").arg(error));
}

void LSPBridge::onRenameFailed(const QString &message, int requestId)
{
    m_renameSnapshots.remove({sender(), requestId});
    m_mainWindow->showNotification(tr("Rename Symbol failed: %1")
                                       .arg(message.isEmpty() ? tr("the server gave no reason.") : message));
}

// None of this client's renames will be answered. Keys are plain QObject
// pointers, compared and never cast: from destroyed() the object is already
// in ~QObject, and even a static_cast to LSPClient is undefined there.
void LSPBridge::forgetRenamesOf(const QObject *client)
{
    for (auto it = m_renameSnapshots.begin(); it != m_renameSnapshots.end();)
        it = it.key().first == client ? m_renameSnapshots.erase(it) : std::next(it);
}

// The server was dropped as unresponsive; the client is still alive.
void LSPBridge::onClientDisconnected()
{
    forgetRenamesOf(sender());
}

void LSPBridge::onClientDestroyed(QObject *client)
{
    forgetRenamesOf(client);
}
