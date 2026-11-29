// S3 suite: the fake LSP server (test_s3_lsp.h). It logs every message it
// receives, one JSON object per line, keeps a UTF-16 shadow of each open
// document by applying the changes it is sent, answers hover with that shadow,
// definition from it and completion with one item. A shadow that equals the buffer after a flush proves
// the client's ranges, versions and order. It runs before any QApplication.
#include "test_s3_lsp.h"

#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>

#include <cstdio>

namespace {

// Lines end at CRLF, LF or CR, as in LSP and Scintilla.
int offsetOf(const QString &text, int line, int character)
{
    int at = 0;
    for (int l = 0; l < line && at < text.size(); ++at) {
        if (text[at] == QLatin1Char('\r') && at + 1 < text.size() && text[at + 1] == QLatin1Char('\n'))
            ++at;
        if (text[at] == QLatin1Char('\n') || text[at] == QLatin1Char('\r'))
            ++l;
    }
    return qMin(at + character, int(text.size()));
}

void applyChanges(QString *shadow, const QJsonArray &changes)
{
    for (const QJsonValue &value : changes) {
        const QJsonObject change = value.toObject();
        if (!change.contains(QStringLiteral("range"))) {
            *shadow = change[QStringLiteral("text")].toString();
            continue;
        }
        const QJsonObject start = change[QStringLiteral("range")][QStringLiteral("start")].toObject();
        const QJsonObject end = change[QStringLiteral("range")][QStringLiteral("end")].toObject();
        const int from = offsetOf(*shadow, start[QStringLiteral("line")].toInt(),
                                  start[QStringLiteral("character")].toInt());
        const int to = offsetOf(*shadow, end[QStringLiteral("line")].toInt(),
                                end[QStringLiteral("character")].toInt());
        shadow->replace(from, to - from, change[QStringLiteral("text")].toString());
    }
}

struct FakeServer {
    QFile log;
    QJsonValue sync = QJsonValue(QJsonValue::Undefined);  // undefined: textDocumentSync absent
    QHash<QString, QString> text;
    QHash<QString, int> version;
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

void reply(const QJsonValue &id, const QJsonValue &result)
{
    const QByteArray body = QJsonDocument(QJsonObject{{"jsonrpc", "2.0"}, {"id", id}, {"result", result}})
                                .toJson(QJsonDocument::Compact);
    std::printf("Content-Length: %d\r\n\r\n%s", int(body.size()), body.constData());
    std::fflush(stdout);
}

bool isWordAt(const QString &text, int i)
{
    return i >= 0 && i < text.size() && (text[i].isLetterOrNumber() || text[i] == QLatin1Char('_'));
}

// The first whole-word occurrence of the identifier under the position.
QJsonValue definitionFrom(const QString &shadow, const QJsonObject &params)
{
    const QJsonObject pos = params[QStringLiteral("position")].toObject();
    const int at = offsetOf(shadow, pos[QStringLiteral("line")].toInt(), pos[QStringLiteral("character")].toInt());
    int from = at, to = at;
    while (isWordAt(shadow, from - 1)) --from;
    while (isWordAt(shadow, to)) ++to;
    const QString word = shadow.mid(from, to - from);
    if (word.isEmpty())
        return QJsonValue::Null;
    int hit = int(shadow.indexOf(word));
    while (hit >= 0 && (isWordAt(shadow, hit - 1) || isWordAt(shadow, hit + int(word.size()))))
        hit = int(shadow.indexOf(word, hit + 1));
    const int line = int(shadow.left(hit).count(QLatin1Char('\n')));
    const int character = hit - int(shadow.lastIndexOf(QLatin1Char('\n'), hit - 1) + 1);
    const QJsonObject start{{"line", line}, {"character", character}};
    return QJsonObject{{"uri", params[QStringLiteral("textDocument")][QStringLiteral("uri")]},
                       {"range", QJsonObject{{"start", start}, {"end", start}}}};
}

// A version that is not the last one plus one replaces the shadow with an
// error text, so the suite's shadow comparison fails and says why.
void serverDidChange(FakeServer *server, const QJsonObject &params)
{
    const QJsonObject doc = params[QStringLiteral("textDocument")].toObject();
    const QString uri = doc[QStringLiteral("uri")].toString();
    const int v = doc[QStringLiteral("version")].toInt();
    if (v != server->version.value(uri) + 1) {
        server->text[uri] = QStringLiteral("VERSION ERROR: %1 after %2").arg(v).arg(server->version.value(uri));
        return;
    }
    server->version[uri] = v;
    applyChanges(&server->text[uri], params[QStringLiteral("contentChanges")].toArray());
}

void serve(FakeServer *server, const QJsonObject &message)
{
    const QString method = message[QStringLiteral("method")].toString();
    const QJsonObject params = message[QStringLiteral("params")].toObject();
    const QJsonObject doc = params[QStringLiteral("textDocument")].toObject();
    const QString uri = doc[QStringLiteral("uri")].toString();
    const QJsonValue id = message[QStringLiteral("id")];
    if (method == QLatin1String("initialize")) {
        QJsonObject caps{{"definitionProvider", true}};
        if (!server->sync.isUndefined())
            caps[QStringLiteral("textDocumentSync")] = server->sync;
        reply(id, QJsonObject{{"capabilities", caps}});
    } else if (method == QLatin1String("textDocument/didOpen")) {
        server->text[uri] = doc[QStringLiteral("text")].toString();
        server->version[uri] = doc[QStringLiteral("version")].toInt();
    } else if (method == QLatin1String("textDocument/didChange")) {
        serverDidChange(server, params);
    } else if (method == QLatin1String("textDocument/hover")) {
        reply(id, QJsonObject{{"contents", server->text.value(uri)}});
    } else if (method == QLatin1String("textDocument/definition")) {
        reply(id, definitionFrom(server->text.value(uri), params));
    } else if (message.contains(QStringLiteral("id"))) {
        const QJsonArray oneItem{QJsonObject{{"label", "fake_item"}}};
        reply(id, method == QLatin1String("textDocument/completion") ? QJsonValue(oneItem) : QJsonValue());
    }
}

} // namespace

int runFakeServer(const QString &logPath, const QByteArray &sync)
{
    FakeServer server;
    server.log.setFileName(logPath);
    if (!server.log.open(QIODevice::Append))
        return 2;
    if (sync != "absent")
        server.sync = QJsonDocument::fromJson("[" + sync + "]").array().at(0);
    QJsonObject message;
    while (readMessage(&message)) {
        server.log.write(QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n');
        server.log.flush();
        if (message[QStringLiteral("method")].toString() == QLatin1String("exit"))
            break;
        serve(&server, message);
    }
    return 0;
}
