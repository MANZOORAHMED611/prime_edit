// E2 suite: the fake language server (test_e2_lsp.h). It runs before any
// QApplication, reads framed messages from stdin, logs each method and
// answers as its mode says.
#include "test_e2_lsp.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>

#include <chrono>
#include <cstdio>
#include <thread>

namespace {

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

void floodStderr(int mebibytes)
{
    const QByteArray chunk(64 * 1024, 'E');
    for (int i = 0; i < mebibytes * 16; ++i)
        std::fwrite(chunk.constData(), 1, size_t(chunk.size()), stderr);
    std::fflush(stderr);
}

// What the fake does on initialize; false when it exits instead.
bool answerInitialize(const QString &mode, const QJsonValue &id)
{
    if (mode == QLatin1String("exitinit"))
        return false;
    if (mode == QLatin1String("initerror")) {
        send(QJsonObject{{"id", id}, {"error", QJsonObject{{"code", -32603}, {"message", "boom"}}}});
        return true;
    }
    if (mode.startsWith(QLatin1String("stderrflood=")))
        floodStderr(mode.mid(12).toInt());
    send(QJsonObject{{"id", id},
                     {"result", QJsonObject{{"capabilities", QJsonObject{{"textDocumentSync", 1},
                                                                         {"hoverProvider", true}}}}}});
    return true;
}

} // namespace

QStringList e2ServerArgs(const QString &logPath, const QString &mode)
{
    return QStringList{QStringLiteral("--fake-lsp-e2"), logPath, mode};
}

int runE2FakeServer(const QString &logPath, const QString &mode)
{
    QFile log(logPath);
    if (!log.open(QIODevice::Append | QIODevice::Unbuffered))
        return 2;
    QJsonObject message;
    while (readMessage(&message)) {
        const QString method = message[QStringLiteral("method")].toString();
        log.write(method.toUtf8() + '\n');
        const QJsonValue id = message[QStringLiteral("id")];
        if (method == QLatin1String("initialize") && !answerInitialize(mode, id))
            return 3;
        if (method == QLatin1String("shutdown")) {
            // Bounded, so a crashed suite leaves no process behind for long.
            if (mode == QLatin1String("noshutdown")) {
                std::this_thread::sleep_for(std::chrono::seconds(30));
                return 4;
            }
            send(QJsonObject{{"id", id}, {"result", QJsonValue::Null}});
        }
        if (method == QLatin1String("exit"))
            return 0;
    }
    return 0;
}
