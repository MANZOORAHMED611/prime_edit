#include "lspclient.h"
#include "document.h"
#include <QJsonArray>
#include <QDebug>
#include <QFileInfo>
#include <QUrl>
#include <QCoreApplication>
#include <QMetaMethod>

namespace {

// Largest message body accepted. The biggest real replies (workspace symbols,
// semantic tokens of a very large file) are a few MiB; 64 MiB leaves an order
// of magnitude of headroom while bounding what a broken server can make the
// editor buffer, and keeps every frame offset well inside int.
constexpr qint64 kMaxLspContentLength = 64 * 1024 * 1024;
// A header block is one or two short lines; anything longer is not LSP.
constexpr int kMaxLspHeaderBlock = 64 * 1024;
// Bytes kept from unterminated junk: enough to hold the start of a header
// that the next read completes.
constexpr int kLspJunkTail = 256;
// JSON-RPC 2.0 error code for a request whose method the client does not handle.
constexpr int kMethodNotFound = -32601;
// Server stderr kept for diagnostics; the rest is read and dropped, so a
// chatty server cannot make Qt buffer it without end.
constexpr int kStderrTail = 4096;

// Content-Length of an LSP header block, or -1 when it is missing or not a
// positive integer no larger than kMaxLspContentLength. Parsed as 64-bit so
// values past INT_MAX are rejected rather than wrapped.
qint64 lspContentLength(const QByteArray &headers)
{
    for (const QByteArray &rawLine : headers.split('\n')) {
        const QByteArray line = rawLine.trimmed();
        const int colon = line.indexOf(':');
        if (colon < 0 || line.left(colon).trimmed().toLower() != "content-length")
            continue;
        bool ok = false;
        const qint64 length = line.mid(colon + 1).trimmed().toLongLong(&ok);
        return ok && length > 0 && length <= kMaxLspContentLength ? length : -1;
    }
    return -1;
}

} // namespace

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
    connect(m_process, &QProcess::readyReadStandardError, this, &LSPClient::onReadyReadStderr);
    connect(m_process, &QProcess::bytesWritten, this, [this] { m_lastWriteProgress.restart(); });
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
    params["rootUri"] = uriFromPath(m_rootPath);

    QJsonObject capabilities;
    QJsonObject textDocument;
    textDocument["synchronization"] = QJsonObject{{"dynamicRegistration", false}};
    textDocument["completion"] = QJsonObject{{"dynamicRegistration", false}};
    textDocument["hover"] = QJsonObject{{"dynamicRegistration", false}};
    textDocument["definition"] = QJsonObject{{"dynamicRegistration", false}};
    textDocument["references"] = QJsonObject{{"dynamicRegistration", false}};
    capabilities["textDocument"] = textDocument;
    capabilities["workspace"] = QJsonObject{{"applyEdit", true}};
    params["capabilities"] = capabilities;

    sendRequest("initialize", params);
    m_initializing = true;
}

void LSPClient::shutdown()
{
    beginShutdown();
    finishShutdown(QDeadlineTimer(kShutdownWaitMs));
}

// shutdown and exit are written now, not when the event loop next runs, so
// a caller stopping several servers lets them all exit at once.
void LSPClient::beginShutdown()
{
    m_initializing = false;  // a deliberate stop is no failed start
    if (m_process && m_process->state() == QProcess::Running) {
        sendRequest("shutdown", QJsonObject());
        sendNotification("exit", QJsonObject());
        m_process->waitForBytesWritten(0);
    }
}

// Waits for the server to exit until the deadline, which callers stopping
// several servers share, then kills it.
void LSPClient::finishShutdown(const QDeadlineTimer &deadline)
{
    if (m_process && m_process->state() == QProcess::Running) {
        m_process->waitForFinished(int(qMax<qint64>(0, deadline.remainingTime())));
        if (m_process->state() == QProcess::Running) {
            m_process->kill();
            m_process->waitForFinished(1000);  // reap it; SIGKILL is immediate
        }
    }

    if (m_process) {
        m_process->deleteLater();
        m_process = nullptr;
    }

    m_initialized = false;
}

// The server answered initialize with an error, or exited before answering:
// it is stopped and sent nothing more, and the user is told (disconnected
// reaches the status bar through the bridge, as for a dropped server).
void LSPClient::failInitialize(const QString &reason)
{
    const QString message =
        tr("Language server %1 could not start: %2. Its language features are off until a file "
           "of its language is opened again, which restarts it.").arg(m_serverCommand, reason);
    qWarning().noquote() << "LSP:" << message;
    m_initializing = false;
    m_initialized = false;
    m_pendingRequests.clear();
    m_buffer.clear();
    if (m_process && m_process->state() != QProcess::NotRunning) {
        // Killed on purpose: not reported as a crash on top of the reason.
        disconnect(m_process, &QProcess::errorOccurred, this, &LSPClient::onProcessError);
        m_process->kill();
        m_process->waitForFinished(1000);
    }
    emit disconnected(message);
    emit errorOccurred(message);
}

void LSPClient::onReadyReadStderr()
{
    if (!m_process) return;
    m_stderrTail.append(m_process->readAllStandardError());
    if (m_stderrTail.size() > kStderrTail)
        m_stderrTail.remove(0, m_stderrTail.size() - kStderrTail);
}

// The request id, or -1 when nothing was sent.
int LSPClient::sendPositionRequest(const QString &method, const QString &uri, int line, int character,
                                   QJsonObject params)
{
    if (!m_initialized) return -1;

    params["textDocument"] = QJsonObject{{"uri", uri}};
    params["position"] = QJsonObject{{"line", line}, {"character", character}};
    return sendRequest(method, params);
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
    const int id = sendPositionRequest("textDocument/rename", uri, line, character,
                                       QJsonObject{{"newName", newName}});
    if (id >= 0)
        emit renameRequested(id);
}

// RFC 8089 file URIs, percent-encoded, as servers expect: "file://" + path
// is not a URI once the path holds a space, '#', '%' or non-ASCII.
QString LSPClient::uriFromPath(const QString &path)
{
    return QUrl::fromLocalFile(path).toString(QUrl::FullyEncoded);
}

// Empty for a URI that names no local file.
QString LSPClient::pathFromUri(const QString &uri)
{
    const QUrl url(uri);
    return url.isLocalFile() ? url.toLocalFile() : QString();
}

bool LSPClient::isRunning() const
{
    return m_process && m_process->state() == QProcess::Running;
}

int LSPClient::sendRequest(const QString &method, const QJsonObject &params)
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
    return id;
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

    // Asynchronous: QProcess buffers what the pipe does not take yet and
    // writes it from the event loop, so the GUI thread never waits on the
    // server. A server that stops reading lets the buffer grow; past the cap,
    // and with no progress for the stall time, it is dropped instead of
    // letting the editor's memory grow without end. Nothing pending before
    // this write means nothing was stalled, so the clock starts now.
    if (m_process && m_process->state() == QProcess::Running) {
        if (m_process->bytesToWrite() == 0 || !m_lastWriteProgress.isValid())
            m_lastWriteProgress.restart();
        m_process->write(message_data);
        if (m_process->bytesToWrite() > s_maxPendingWrite && m_lastWriteProgress.elapsed() >= s_writeStallMs)
            dropUnresponsiveServer();
    }
}

qint64 LSPClient::s_maxPendingWrite = LSPClient::kMaxPendingWrite;
int LSPClient::s_writeStallMs = LSPClient::kWriteStallMs;

void LSPClient::setPendingWriteLimitForTest(qint64 bytes, int stallMs)
{
    s_maxPendingWrite = bytes > 0 ? bytes : kMaxPendingWrite;
    s_writeStallMs = stallMs > 0 ? stallMs : kWriteStallMs;
}

// SIGKILL ends the process at once, so the wait only reaps it; it is bounded
// in case the kernel is slow. The server's language features are gone until
// the next file open starts it again.
void LSPClient::dropUnresponsiveServer()
{
    const QString message =
        tr("Language server %1 stopped reading its input and was disconnected. Its language "
           "features are off until a file of its language is opened again, which restarts it.")
            .arg(m_serverCommand);
    qWarning().noquote() << "LSP:" << message << m_process->bytesToWrite() << "bytes unsent";
    m_initialized = false;
    m_pendingRequests.clear();
    m_process->kill();
    m_process->waitForFinished(1000);
    emit disconnected(message);
    emit errorOccurred(message);
}

void LSPClient::onReadyRead()
{
    m_buffer.append(m_process->readAllStandardOutput());
    while (takeMessage()) {
    }
}

// Removes one frame from the front of m_buffer and handles it if it is valid.
// Returns false when no complete frame is buffered; every true return has
// shrunk m_buffer, so onReadyRead's loop always ends.
//
// Recovery: bytes before the last "Content-Length:" of a header block are
// junk (the body of a dropped frame, a log line with no newline) and are
// dropped, so the header behind them still parses. A block with no valid
// Content-Length (missing, not a number, <= 0, over kMaxLspContentLength) is
// dropped whole and reading continues; keeping the connection keeps the
// user's language features when a server emits one bad frame. After this
// returns false m_buffer holds at most kMaxLspHeaderBlock bytes of
// unterminated input, or one header block (<= kMaxLspHeaderBlock) plus one
// body (<= kMaxLspContentLength).
bool LSPClient::takeMessage()
{
    const int headerEnd = m_buffer.indexOf("\r\n\r\n");
    if (headerEnd < 0) {
        if (m_buffer.size() > kMaxLspHeaderBlock)
            m_buffer = m_buffer.right(kLspJunkTail);
        return false;
    }
    const int key = m_buffer.left(headerEnd).toLower().lastIndexOf("content-length:");
    if (key > 0) {
        m_buffer.remove(0, key);
        return true;
    }
    const int messageStart = headerEnd + 4;
    const qint64 length = key < 0 || headerEnd > kMaxLspHeaderBlock ? -1 : lspContentLength(m_buffer.left(headerEnd));
    if (length < 0) {
        qWarning() << "LSP: dropping a header block without a valid Content-Length";
        m_buffer.remove(0, messageStart);
        return true;
    }
    // Both terms are bounded, so the sum cannot overflow an int.
    const int frameEnd = messageStart + int(length);
    if (m_buffer.size() < frameEnd)
        return false;
    const QByteArray messageData = m_buffer.mid(messageStart, int(length));
    m_buffer.remove(0, frameEnd);

    const QJsonObject message = parseMessage(messageData);
    if (!message.isEmpty())
        processMessage(message);
    return true;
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
    if (m_initializing) {
        onReadyReadStderr();
        const QByteArray lastLine = m_stderrTail.trimmed().split('\n').last().trimmed();
        QString reason = m_process && m_process->exitStatus() == QProcess::CrashExit
            ? tr("it crashed while starting")
            : tr("it exited with code %1 while starting").arg(exitCode);
        if (!lastLine.isEmpty())
            reason += QStringLiteral(" (%1)").arg(QString::fromUtf8(lastLine.right(200)));
        failInitialize(reason);
    }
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

// JSON-RPC 2.0: a message with a method is a request when it has an id and a
// notification when it has none; one with an id and no method is a response.
// A server numbers its own requests, so a request's id can equal a pending
// request of ours and must never be matched against m_pendingRequests.
void LSPClient::processMessage(const QJsonObject &message)
{
    const bool hasId = message.contains("id");
    if (message.contains("method")) {
        const QString method = message["method"].toString();
        if (hasId)
            handleServerRequest(message["id"], method, message["params"]);
        else
            handleNotification(method, message["params"].toObject());
    } else if (hasId) {
        handleResponse(message);
    }
}

// Every server request gets exactly one reply. workspace/applyEdit goes to
// the bridge, which replies. Settings are not configurable yet, so
// workspace/configuration answers null for each item asked, which the spec
// defines as "no setting"; a registration or progress token is accepted
// (null result); anything else is MethodNotFound.
void LSPClient::handleServerRequest(const QJsonValue &id, const QString &method, const QJsonValue &params)
{
    QJsonObject reply{{"jsonrpc", "2.0"}, {"id", id}};
    if (method == QLatin1String("workspace/applyEdit")
        && isSignalConnected(QMetaMethod::fromSignal(&LSPClient::applyEditRequested))) {
        emit applyEditRequested(id, params.toObject()["edit"].toObject());  // the receiver replies
        return;
    }
    if (method == QLatin1String("workspace/applyEdit")) {
        reply["result"] = QJsonObject{{"applied", false}, {"failureReason", "no editor is attached"}};
    } else if (method == QLatin1String("workspace/configuration")) {
        QJsonArray nulls;
        for (int i = 0; i < params.toObject()["items"].toArray().size(); ++i)
            nulls.append(QJsonValue::Null);
        reply["result"] = nulls;
    } else if (method == QLatin1String("client/registerCapability")
               || method == QLatin1String("client/unregisterCapability")
               || method == QLatin1String("window/workDoneProgress/create")) {
        reply["result"] = QJsonValue::Null;
    } else {
        reply["error"] = QJsonObject{{"code", kMethodNotFound},
                                     {"message", QStringLiteral("Unhandled method %1").arg(method)}};
    }
    writeMessage(reply);
}

void LSPClient::handleInitializeResult(const QJsonObject &result)
{
    m_initializing = false;
    m_syncKind = parseSyncKind(result["capabilities"].toObject());
    m_saveKind = parseSaveKind(result["capabilities"].toObject());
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

    if (method == "initialize" && response.contains("error")) {
        const QString error = response["error"].toObject()["message"].toString();
        failInitialize(tr("it answered initialize with an error: %1").arg(error));
    } else if (method == "initialize") {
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
        if (response.contains("error"))
            emit renameFailed(response["error"].toObject()["message"].toString(), id);
        else
            emit renameResult(result.toObject(), id);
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
