// C3 suite: the fake language server (test_c3_lsp.h). It runs before any
// QApplication, reads framed messages from stdin, logs each one and answers
// as its modes say.
#include "test_c3_lsp.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QStringList>

#include <chrono>
#include <cstdio>
#include <thread>

namespace {

struct FakeServer {
    QFile log;
    QStringList modes;
    QString renameFile;
    QString applyEditFile;
    QString referencesFile;  // W2: the textDocument/references answer
    bool has(const char *mode) const { return modes.contains(QLatin1String(mode)); }
};

bool readMessage(QJsonObject *message)
{
    char line[256];
    qint64 length = -1;
    while (std::fgets(line, sizeof line, stdin)) {
        const QByteArray header = QByteArray(line).trimmed();
        if (header.isEmpty())
            break;
        if (header.startsWith("Content-Length:"))
            length = header.mid(15).trimmed().toLongLong();
    }
    if (length < 0)
        return false;
    QByteArray body(length, '\0');
    if (std::fread(body.data(), 1, size_t(length), stdin) != size_t(length))
        return false;
    *message = QJsonDocument::fromJson(body).object();
    return true;
}

void send(QJsonObject message)
{
    message[QStringLiteral("jsonrpc")] = QStringLiteral("2.0");
    const QByteArray body = QJsonDocument(message).toJson(QJsonDocument::Compact);
    std::printf("Content-Length: %d\r\n\r\n%s", int(body.size()), body.constData());
    std::fflush(stdout);
}

void reply(const QJsonValue &id, const QJsonValue &result)
{
    send(QJsonObject{{"id", id}, {"result", result}});
}

QJsonObject capabilities(const FakeServer &server)
{
    QJsonObject sync{{"openClose", true}, {"change", 2}};
    if (server.has("save-text"))
        sync[QStringLiteral("save")] = QJsonObject{{"includeText", true}};
    else if (server.has("save-plain"))
        sync[QStringLiteral("save")] = QJsonObject{{"includeText", false}};
    return QJsonObject{{"textDocumentSync", sync}, {"hoverProvider", true},
                       {"renameProvider", true}, {"definitionProvider", true}};
}

// Four server-to-client requests. The first reuses the pending hover's id, as
// a server numbering its own requests from 1 does.
void sendServerRequests(const QJsonValue &hoverId)
{
    const QJsonArray items{QJsonObject{{"section", "a"}}, QJsonObject{{"section", "b"}}};
    send(QJsonObject{{"id", hoverId}, {"method", "workspace/configuration"},
                     {"params", QJsonObject{{"items", items}}}});
    send(QJsonObject{{"id", "reg-1"}, {"method", "client/registerCapability"},
                     {"params", QJsonObject{{"registrations", QJsonArray()}}}});
    send(QJsonObject{{"id", 1000}, {"method", "window/workDoneProgress/create"},
                     {"params", QJsonObject{{"token", "t"}}}});
    send(QJsonObject{{"id", 1001}, {"method", "custom/unknown"}, {"params", QJsonObject()}});
}

void publishOneError(const QString &uri)
{
    const QJsonObject range{{"start", QJsonObject{{"line", 0}, {"character", 0}}},
                            {"end", QJsonObject{{"line", 0}, {"character", 3}}}};
    const QJsonArray diagnostics{QJsonObject{{"range", range}, {"severity", 1}, {"message", "fake error"}}};
    send(QJsonObject{{"method", "textDocument/publishDiagnostics"},
                     {"params", QJsonObject{{"uri", uri}, {"diagnostics", diagnostics}}}});
}

QJsonValue renameReply(const FakeServer &server)
{
    QFile file(server.renameFile);
    if (!file.open(QIODevice::ReadOnly))
        return QJsonValue::Null;
    return QJsonDocument::fromJson(file.readAll()).object();
}

// D3: a workspace/applyEdit request carrying the WorkspaceEdit in the file.
void sendApplyEdit(const FakeServer &server)
{
    QFile file(server.applyEditFile);
    const QJsonObject edit = file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object()
                                                            : QJsonObject();
    send(QJsonObject{{"id", "apply-1"}, {"method", "workspace/applyEdit"},
                     {"params", QJsonObject{{"label", "fake edit"}, {"edit", edit}}}});
}

// W2: the Location[] held in the file, as the answer to textDocument/references.
QJsonValue referencesReply(const FakeServer &server)
{
    QFile file(server.referencesFile);
    if (!file.open(QIODevice::ReadOnly))
        return QJsonValue::Null;
    return QJsonDocument::fromJson(file.readAll()).array();
}

QJsonValue definitionReply(const QJsonObject &params)
{
    const QJsonObject start{{"line", 1}, {"character", 0}};
    return QJsonObject{{"uri", params[QStringLiteral("textDocument")][QStringLiteral("uri")]},
                       {"range", QJsonObject{{"start", start}, {"end", start}}}};
}

// Returns false when the server should stop.
bool serve(const FakeServer &server, const QJsonObject &message)
{
    const QString method = message[QStringLiteral("method")].toString();
    const QJsonObject params = message[QStringLiteral("params")].toObject();
    const QJsonValue id = message[QStringLiteral("id")];
    if (method == QLatin1String("exit"))
        return false;
    if (method == QLatin1String("initialize")) {
        reply(id, QJsonObject{{"capabilities", capabilities(server)}});
        return !server.has("exit-after-init");
    }
    if (method == QLatin1String("textDocument/didOpen") && server.has("diagnose"))
        publishOneError(params[QStringLiteral("textDocument")][QStringLiteral("uri")].toString());
    if (method == QLatin1String("textDocument/hover")) {
        if (server.has("server-requests"))
            sendServerRequests(id);
        if (!server.applyEditFile.isEmpty())
            sendApplyEdit(server);
        reply(id, QJsonObject{{"contents", server.has("server-requests") ? "REAL HOVER" : "hover"}});
    } else if (method == QLatin1String("textDocument/rename") && server.has("rename-error")) {
        send(QJsonObject{{"id", id}, {"error", QJsonObject{{"code", -32803}, {"message", "Cannot rename here"}}}});
    } else if (method == QLatin1String("textDocument/rename")) {
        if (server.has("rename-slow"))  // time for the user to type
            std::this_thread::sleep_for(std::chrono::milliseconds(800));
        reply(id, renameReply(server));
    } else if (method == QLatin1String("textDocument/definition")) {
        reply(id, definitionReply(params));
    } else if (method == QLatin1String("textDocument/references") && !server.referencesFile.isEmpty()) {
        reply(id, referencesReply(server));
    } else if (!method.isEmpty() && message.contains(QStringLiteral("id"))) {
        reply(id, QJsonValue::Null);
    }
    return true;
}

// Never reads stdin, so the client's writes back up once the pipe is full.
int runDeaf()
{
    reply(1, QJsonObject{{"capabilities", QJsonObject{{"textDocumentSync", 2}}}});
    std::this_thread::sleep_for(std::chrono::seconds(60));
    return 0;
}

} // namespace

int runC3FakeServer(const QString &logPath, const QString &modes)
{
    FakeServer server;
    for (const QString &mode : modes.split(QLatin1Char(','))) {
        if (mode.startsWith(QLatin1String("rename=")))
            server.renameFile = mode.mid(7);
        if (mode.startsWith(QLatin1String("apply-edit=")))
            server.applyEditFile = mode.mid(11);
        if (mode.startsWith(QLatin1String("references=")))
            server.referencesFile = mode.mid(11);
        server.modes << mode;
    }
    if (server.has("deaf"))
        return runDeaf();
    server.log.setFileName(logPath);
    if (!server.log.open(QIODevice::Append))
        return 2;
    QJsonObject message;
    while (readMessage(&message)) {
        server.log.write(QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n');
        server.log.flush();
        if (!serve(server, message))
            break;
    }
    return 0;
}
