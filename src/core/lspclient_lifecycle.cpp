// LSPClient, lifecycle: starting the server and the initialize handshake,
// its failures, stderr, and stopping (alone, or several against one
// deadline). Split from lspclient.cpp, which keeps the framing and request
// plumbing, to keep each file under 500 lines.
#include "lspclient.h"

#include <QCoreApplication>
#include <QDebug>

namespace {

// Server stderr kept for diagnostics; the rest is read and dropped, so a
// chatty server cannot make Qt buffer it without end.
constexpr int kStderrTail = 4096;

} // namespace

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
// it is stopped and sent nothing more, and the user is told (the bridge
// shows initializeFailed in the notification bar, once per server command).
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
    emit initializeFailed(message);
    emit errorOccurred(message);
}

void LSPClient::onReadyReadStderr()
{
    if (!m_process) return;
    m_stderrTail.append(m_process->readAllStandardError());
    if (m_stderrTail.size() > kStderrTail)
        m_stderrTail.remove(0, m_stderrTail.size() - kStderrTail);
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

void LSPClient::handleInitializeResult(const QJsonObject &result)
{
    m_initializing = false;
    m_syncKind = parseSyncKind(result["capabilities"].toObject());
    m_saveKind = parseSaveKind(result["capabilities"].toObject());
    m_initialized = true;
    sendNotification("initialized", QJsonObject());
    emit initialized();
}
