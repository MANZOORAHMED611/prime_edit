// LSPClient, document side (spec 2026-11-28-scintilla-migration 3.8.1): the
// textDocument/did* notifications, the tracked documents and their pending
// edits, the capabilities that govern them, and WorkspaceEdit parsing. Split
// from lspclient.cpp, which keeps the process, framing and request plumbing,
// to keep each file under 500 lines.
#include "lspclient.h"
#include "document.h"

#include <QJsonArray>

void LSPClient::didOpen(const QString &uri, const QString &languageId, const QString &text)
{
    if (!m_initialized) return;

    QJsonObject params;
    QJsonObject textDocument;
    textDocument["uri"] = uri;
    textDocument["languageId"] = languageId;
    textDocument["version"] = 1;
    textDocument["text"] = text;
    params["textDocument"] = textDocument;

    // The first didChange then carries version 2.
    m_documentVersions[uri] = 1;
    sendNotification("textDocument/didOpen", params);
}

void LSPClient::didChange(const QString &uri, const QString &text)
{
    if (!m_initialized || m_syncKind == LspSyncKind::None) return;

    LspContentChange whole;
    whole.full = true;
    whole.text = text;
    sendNotification("textDocument/didChange",
                     didChangeParams(uri, ++m_documentVersions[uri], {whole}));
}

void LSPClient::didChange(const QString &uri, const QVector<LspContentChange> &changes)
{
    if (!m_initialized || m_syncKind == LspSyncKind::None || changes.isEmpty()) return;

    sendNotification("textDocument/didChange",
                     didChangeParams(uri, ++m_documentVersions[uri], changes));
}

// LSP 3.17 DidChangeTextDocumentParams. A change with a range replaces that
// range; one without replaces the whole text. Positions are UTF-16.
QJsonObject LSPClient::didChangeParams(const QString &uri, int version,
                                       const QVector<LspContentChange> &changes)
{
    QJsonArray contentChanges;
    for (const LspContentChange &change : changes) {
        QJsonObject event{{"text", change.text}};
        if (!change.full) {
            event["range"] = QJsonObject{
                {"start", QJsonObject{{"line", change.startLine}, {"character", change.startChar}}},
                {"end", QJsonObject{{"line", change.endLine}, {"character", change.endChar}}}};
        }
        contentChanges.append(event);
    }
    return QJsonObject{{"textDocument", QJsonObject{{"uri", uri}, {"version", version}}},
                       {"contentChanges", contentChanges}};
}

namespace {

LspTextEdit parseTextEdit(const QJsonObject &edit)
{
    const QJsonObject start = edit["range"].toObject()["start"].toObject();
    const QJsonObject end = edit["range"].toObject()["end"].toObject();
    return LspTextEdit{start["line"].toInt(), start["character"].toInt(), end["line"].toInt(),
                       end["character"].toInt(), edit["newText"].toString()};
}

LspDocumentEdit parseDocumentEdit(const QString &uri, const QJsonValue &version, const QJsonArray &edits)
{
    LspDocumentEdit doc{uri, version.isDouble() ? version.toInt() : -1, {}, false};
    for (const QJsonValue &edit : edits)
        doc.edits.append(parseTextEdit(edit.toObject()));
    return doc;
}

} // namespace

bool LSPClient::parseWorkspaceEdit(const QJsonObject &workspaceEdit, QVector<LspDocumentEdit> *out,
                                   QString *error)
{
    out->clear();
    if (workspaceEdit.contains("documentChanges")) {
        for (const QJsonValue &value : workspaceEdit["documentChanges"].toArray()) {
            const QJsonObject change = value.toObject();
            if (change.contains("kind")) {
                *error = QStringLiteral("it would %1 a file").arg(change["kind"].toString());
                return false;
            }
            const QJsonObject doc = change["textDocument"].toObject();
            out->append(parseDocumentEdit(doc["uri"].toString(), doc["version"], change["edits"].toArray()));
            out->last().sequential = true;
        }
        return true;
    }
    const QJsonObject changes = workspaceEdit["changes"].toObject();
    for (auto it = changes.begin(); it != changes.end(); ++it)
        out->append(parseDocumentEdit(it.key(), QJsonValue::Null, it.value().toArray()));
    return true;
}

const LSPClient::OpenDocument *LSPClient::openDocumentForPath(const QString &path) const
{
    for (const auto &entry : m_openDocuments)
        if (entry.second.doc && entry.second.doc->filePath() == path)
            return &entry.second;
    return nullptr;
}

int LSPClient::versionForPath(const QString &path) const
{
    const OpenDocument *open = openDocumentForPath(path);
    return open ? m_documentVersions.value(open->uri, -1) : -1;
}

// A document opened after the request was sent is unchanged while it is
// still at its didOpen version (1).
bool LSPClient::changedSinceRename(const QString &path) const
{
    const OpenDocument *open = openDocumentForPath(path);
    if (!open) return false;
    return open->tracker->hasPending() || versionForPath(path) != m_renameVersions.value(path, 1);
}

// textDocumentSync is a TextDocumentSyncKind number or an options object
// whose change member is one; anything else syncs nothing.
LspSyncKind LSPClient::parseSyncKind(const QJsonObject &serverCapabilities)
{
    const QJsonValue sync = serverCapabilities["textDocumentSync"];
    const int kind = sync.isObject() ? sync.toObject()["change"].toInt() : sync.toInt();
    if (kind == 2) return LspSyncKind::Incremental;
    if (kind == 1) return LspSyncKind::Full;
    return LspSyncKind::None;
}

// The save member of textDocumentSync options (spec 3.17): absent or false
// sends no didSave, true or SaveOptions sends it, with the text only when
// includeText is true. A bare TextDocumentSyncKind number says nothing about
// saves; it is read as save without text, as VS Code's client does.
LspSaveKind LSPClient::parseSaveKind(const QJsonObject &serverCapabilities)
{
    const QJsonValue sync = serverCapabilities["textDocumentSync"];
    if (sync.isDouble())
        return LspSaveKind::Plain;
    const QJsonValue save = sync.toObject()["save"];
    if (save.isObject())
        return save.toObject()["includeText"].toBool() ? LspSaveKind::WithText : LspSaveKind::Plain;
    return save.toBool() ? LspSaveKind::Plain : LspSaveKind::None;
}

void LSPClient::didClose(const QString &uri)
{
    if (!m_initialized) return;

    QJsonObject params;
    QJsonObject textDocument;
    textDocument["uri"] = uri;
    params["textDocument"] = textDocument;

    m_documentVersions.remove(uri);
    sendNotification("textDocument/didClose", params);
}

void LSPClient::didSave(const QString &uri)
{
    if (!m_initialized) return;

    QJsonObject params;
    QJsonObject textDocument;
    textDocument["uri"] = uri;
    params["textDocument"] = textDocument;

    sendNotification("textDocument/didSave", params);
}

// A LargeFile document's buffer is a view, not the file (spec 3.8.1, 3.8.8).
bool LSPClient::openDocument(Document *doc, const QString &uri, const QString &languageId)
{
    if (!m_initialized || !doc || uri.isEmpty() || doc->isPartialView()) return false;
    if (m_openDocuments.count(doc)) return true;  // another view of an open document

    didOpen(uri, languageId, doc->text());
    OpenDocument &open = m_openDocuments[doc];
    open.doc = doc;
    open.uri = uri;
    open.tracker = std::make_unique<LspChangeTracker>(doc->buffer());
    connect(doc, &Document::bufferReplaced, this, [this, doc] { onBufferReplaced(doc); });
    connect(doc, &QObject::destroyed, this, [this, doc] { forgetDocument(doc); });
    return true;
}

const LspChangeTracker *LSPClient::trackerFor(const Document *doc) const
{
    const auto it = m_openDocuments.find(doc);
    return it == m_openDocuments.end() ? nullptr : it->second.tracker.get();
}

// A load built a new buffer: send its whole text as one change with no range,
// which incremental sync allows. A reload that made it a LargeFile closes it.
void LSPClient::onBufferReplaced(Document *doc)
{
    const auto it = m_openDocuments.find(doc);
    if (it == m_openDocuments.end()) return;
    if (doc->isPartialView()) {
        didClose(it->second.uri);
        disconnect(doc, nullptr, this, nullptr);
        m_openDocuments.erase(it);
        return;
    }
    it->second.tracker->resetToFullText(doc->buffer(), doc->text());
}

// The document's last view closed: the server stops tracking it now, not
// when the Document is deleted later.
void LSPClient::closeDocument(const Document *doc)
{
    const auto it = m_openDocuments.find(doc);
    if (it == m_openDocuments.end()) return;
    didClose(it->second.uri);
    disconnect(doc, nullptr, this, nullptr);
    m_openDocuments.erase(it);
}

// A save went through. Its edits reach the server first, so didSave (and its
// text) describe the same content. A Save As to another path is a close of
// the old URI and an open of the new one, whose didOpen carries the text.
void LSPClient::saveDocument(Document *doc, const QString &uri, const QString &languageId)
{
    const auto it = m_openDocuments.find(doc);
    if (!m_initialized || it == m_openDocuments.end()) return;
    if (it->second.uri != uri) {
        closeDocument(doc);
        if (!openDocument(doc, uri, languageId)) return;
    }
    OpenDocument &open = m_openDocuments.at(doc);
    flushDocument(open);
    if (m_saveKind == LspSaveKind::None) return;
    QJsonObject params{{"textDocument", QJsonObject{{"uri", uri}}}};
    if (m_saveKind == LspSaveKind::WithText)
        params["text"] = doc->text();
    sendNotification("textDocument/didSave", params);
}

// From QObject::destroyed: the Document part is gone, so only the key is used.
void LSPClient::forgetDocument(const Document *doc)
{
    const auto it = m_openDocuments.find(doc);
    if (it == m_openDocuments.end()) return;
    didClose(it->second.uri);
    m_openDocuments.erase(it);
}

void LSPClient::flushChanges()
{
    for (auto &entry : m_openDocuments)
        flushDocument(entry.second);
}

void LSPClient::flushDocument(OpenDocument &open)
{
    if (!open.tracker->hasPending() || !open.doc) return;
    const QVector<LspContentChange> changes = open.tracker->takePending();
    if (m_syncKind == LspSyncKind::Incremental)
        didChange(open.uri, changes);
    else if (m_syncKind == LspSyncKind::Full)
        didChange(open.uri, open.doc->text());
}
