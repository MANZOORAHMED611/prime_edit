#include "lspclient.h"
#include "document.h"
#include <QJsonArray>
#include <QDebug>
#include <QFileInfo>
#include <QCoreApplication>

LSPClient::LSPClient(const QString &serverCommand, const QStringList &args, QObject *parent)
    : QObject(parent)
    , m_process(nullptr)
    , m_serverCommand(serverCommand)
    , m_serverArgs(args)
    , m_nextId(1)
    , m_initialized(false)
{
}

LSPClient::~LSPClient()
{
    shutdown();
}

void LSPClient::initialize(const QString &rootPath)
{
    m_rootPath = rootPath;

    // Start LSP server process
    m_process = new QProcess(this);
    m_process->setProcessChannelMode(QProcess::SeparateChannels);

    connect(m_process, &QProcess::readyReadStandardOutput, this, &LSPClient::onReadyRead);
    connect(m_process, &QProcess::errorOccurred, this, &LSPClient::onProcessError);
    connect(m_process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, &LSPClient::onProcessFinished);

    m_process->start(m_serverCommand, m_serverArgs);

    if (!m_process->waitForStarted(5000)) {
        emit errorOccurred("Failed to start LSP server: " + m_serverCommand);
        return;
    }

    // Send initialize request
    QJsonObject params;
    params["processId"] = QCoreApplication::applicationPid();
    params["rootPath"] = m_rootPath;
    params["rootUri"] = "file://" + m_rootPath;

    QJsonObject capabilities;
    QJsonObject textDocument;
    textDocument["synchronization"] = QJsonObject{{"dynamicRegistration", false}};
    textDocument["completion"] = QJsonObject{{"dynamicRegistration", false}};
    textDocument["hover"] = QJsonObject{{"dynamicRegistration", false}};
    textDocument["definition"] = QJsonObject{{"dynamicRegistration", false}};
    textDocument["references"] = QJsonObject{{"dynamicRegistration", false}};
    capabilities["textDocument"] = textDocument;
    params["capabilities"] = capabilities;

    sendRequest("initialize", params);
}

void LSPClient::shutdown()
{
    if (m_process && m_process->state() == QProcess::Running) {
        sendRequest("shutdown", QJsonObject());
        sendNotification("exit", QJsonObject());

        m_process->waitForFinished(2000);
        if (m_process->state() == QProcess::Running) {
            m_process->kill();
        }
    }

    if (m_process) {
        m_process->deleteLater();
        m_process = nullptr;
    }

    m_initialized = false;
}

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

void LSPClient::sendPositionRequest(const QString &method, const QString &uri, int line, int character,
                                    QJsonObject params)
{
    if (!m_initialized) return;

    params["textDocument"] = QJsonObject{{"uri", uri}};
    params["position"] = QJsonObject{{"line", line}, {"character", character}};
    sendRequest(method, params);
}

void LSPClient::completion(const QString &uri, int line, int character)
{
    sendPositionRequest("textDocument/completion", uri, line, character);
}

void LSPClient::hover(const QString &uri, int line, int character)
{
    sendPositionRequest("textDocument/hover", uri, line, character);
}

void LSPClient::gotoDefinition(const QString &uri, int line, int character)
{
    sendPositionRequest("textDocument/definition", uri, line, character);
}

void LSPClient::references(const QString &uri, int line, int character)
{
    sendPositionRequest("textDocument/references", uri, line, character,
                        QJsonObject{{"context", QJsonObject{{"includeDeclaration", true}}}});
}

void LSPClient::rename(const QString &uri, int line, int character,
                       const QString &newName)
{
    sendPositionRequest("textDocument/rename", uri, line, character,
                        QJsonObject{{"newName", newName}});
}

bool LSPClient::isRunning() const
{
    return m_process && m_process->state() == QProcess::Running;
}

void LSPClient::sendRequest(const QString &method, const QJsonObject &params)
{
    // Every document request sees the server's text up to date (spec 3.8.1).
    if (method.startsWith(QLatin1String("textDocument/")))
        flushChanges();

    int id = m_nextId++;
    m_pendingRequests[id] = method;

    QJsonObject message;
    message["jsonrpc"] = "2.0";
    message["id"] = id;
    message["method"] = method;
    message["params"] = params;
    writeMessage(message);
}

void LSPClient::sendNotification(const QString &method, const QJsonObject &params)
{
    QJsonObject message;
    message["jsonrpc"] = "2.0";
    message["method"] = method;
    message["params"] = params;
    writeMessage(message);
}

void LSPClient::writeMessage(const QJsonObject &message)
{
    QByteArray content = QJsonDocument(message).toJson(QJsonDocument::Compact);

    QString header = QString("Content-Length: %1\r\n\r\n").arg(content.size());
    QByteArray message_data = header.toUtf8() + content;

    if (m_process && m_process->state() == QProcess::Running) {
        m_process->write(message_data);
        m_process->waitForBytesWritten();
    }
}

void LSPClient::onReadyRead()
{
    m_buffer.append(m_process->readAllStandardOutput());

    while (true) {
        // Parse Content-Length header
        int headerEnd = m_buffer.indexOf("\r\n\r\n");
        if (headerEnd == -1) break;

        QString headers = QString::fromUtf8(m_buffer.left(headerEnd));
        QStringList headerLines = headers.split("\r\n");

        int contentLength = 0;
        for (const QString &line : headerLines) {
            if (line.startsWith("Content-Length:")) {
                contentLength = line.mid(15).trimmed().toInt();
                break;
            }
        }

        if (contentLength == 0) {
            m_buffer.remove(0, headerEnd + 4);
            continue;
        }

        int messageStart = headerEnd + 4;
        if (m_buffer.size() < messageStart + contentLength) break;

        QByteArray messageData = m_buffer.mid(messageStart, contentLength);
        m_buffer.remove(0, messageStart + contentLength);

        QJsonObject message = parseMessage(messageData);
        if (!message.isEmpty()) {
            processMessage(message);
        }
    }
}

void LSPClient::onProcessError(QProcess::ProcessError error)
{
    QString errorStr;
    switch (error) {
    case QProcess::FailedToStart:
        errorStr = "LSP server failed to start";
        break;
    case QProcess::Crashed:
        errorStr = "LSP server crashed";
        break;
    default:
        errorStr = "LSP server error";
        break;
    }

    emit errorOccurred(errorStr);
}

void LSPClient::onProcessFinished(int exitCode)
{
    Q_UNUSED(exitCode);
    m_initialized = false;
    emit shutdownComplete();
}

QJsonObject LSPClient::parseMessage(const QByteArray &data)
{
    QJsonParseError error;
    QJsonDocument doc = QJsonDocument::fromJson(data, &error);

    if (error.error != QJsonParseError::NoError) {
        qWarning() << "LSP JSON parse error:" << error.errorString();
        return QJsonObject();
    }

    return doc.object();
}

void LSPClient::processMessage(const QJsonObject &message)
{
    if (message.contains("id")) {
        // This is a response
        handleResponse(message);
    } else if (message.contains("method")) {
        // This is a notification
        QString method = message["method"].toString();
        QJsonObject params = message["params"].toObject();
        handleNotification(method, params);
    }
}

void LSPClient::handleInitializeResult(const QJsonObject &result)
{
    m_syncKind = parseSyncKind(result["capabilities"].toObject());
    m_initialized = true;
    sendNotification("initialized", QJsonObject());
    emit initialized();
}

QVector<CompletionItem> LSPClient::parseCompletionItems(const QJsonValue &result)
{
    const QJsonArray array = result.isObject() ? result.toObject()["items"].toArray() : result.toArray();
    QVector<CompletionItem> items;
    for (const QJsonValue &val : array) {
        QJsonObject obj = val.toObject();
        CompletionItem item;
        item.label = obj["label"].toString();
        item.detail = obj["detail"].toString();
        item.documentation = obj["documentation"].toString();
        item.kind = obj["kind"].toInt();
        items.append(item);
    }
    return items;
}

Location LSPClient::parseLocation(const QJsonObject &location)
{
    Location l;
    l.uri = location["uri"].toString();
    QJsonObject start = location["range"].toObject()["start"].toObject();
    l.line = start["line"].toInt();
    l.character = start["character"].toInt();
    return l;
}

void LSPClient::handleResponse(const QJsonObject &response)
{
    int id = response["id"].toInt();
    QString method = m_pendingRequests.take(id);
    const QJsonValue result = response["result"];

    if (method == "initialize") {
        handleInitializeResult(result.toObject());
    } else if (method == "textDocument/completion") {
        emit completionResult(parseCompletionItems(result));
    } else if (method == "textDocument/hover") {
        QJsonValue contents = result.toObject()["contents"];
        emit hoverResult(contents.isObject() ? contents.toObject()["value"].toString() : contents.toString());
    } else if (method == "textDocument/definition") {
        // A Location, a Location[] (the first is used) or null.
        const QJsonArray arr = result.toArray();
        const QJsonObject first = arr.isEmpty() ? QJsonObject() : arr.first().toObject();
        Location location = parseLocation(result.isArray() ? first : result.toObject());
        if (!location.uri.isEmpty()) {
            emit definitionResult(location);
        }
    } else if (method == "textDocument/references") {
        QVector<Location> locations;
        for (const QJsonValue &val : result.toArray())
            locations.append(parseLocation(val.toObject()));
        emit referencesResult(locations);
    } else if (method == "textDocument/rename") {
        emit renameResult(result.toObject());
    }
}

void LSPClient::handleNotification(const QString &method, const QJsonObject &params)
{
    if (method == "textDocument/publishDiagnostics") {
        QString uri = params["uri"].toString();
        QJsonArray diagnosticsArray = params["diagnostics"].toArray();

        QVector<Diagnostic> diagnostics;
        for (const QJsonValue &val : diagnosticsArray) {
            QJsonObject obj = val.toObject();
            Diagnostic diag;
            diag.message = obj["message"].toString();
            diag.severity = obj["severity"].toInt();

            QJsonObject range = obj["range"].toObject();
            QJsonObject start = range["start"].toObject();
            QJsonObject end = range["end"].toObject();

            diag.line = start["line"].toInt();
            diag.character = start["character"].toInt();
            diag.endLine = end["line"].toInt();
            diag.endCharacter = end["character"].toInt();

            diagnostics.append(diag);
        }

        emit diagnosticsPublished(uri, diagnostics);
    }
}
