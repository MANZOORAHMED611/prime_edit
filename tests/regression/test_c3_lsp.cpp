// C3 suite: LSP client bugs QA found on 1.1.1 (test_c3_lsp.h). This part
// drives LSPClient and LSPManager directly against the fake server.
#include "support.h"
#include "test_c3_lsp.h"

#include "core/lspclient.h"
#include "core/lspmanager.h"

#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPointer>
#include <QSignalSpy>
#include <QStandardPaths>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <memory>
#include <thread>

QList<QJsonObject> c3Logged(const QString &logPath, const QString &method)
{
    QList<QJsonObject> found;
    const QList<QByteArray> lines = regression::readBytes(logPath).split('\n');
    for (const QByteArray &line : lines) {
        const QJsonObject message = QJsonDocument::fromJson(line).object();
        if (line.isEmpty() || message.isEmpty())
            continue;
        const bool isReply = !message.contains(QStringLiteral("method")) && message.contains(QStringLiteral("id"));
        if (method.isEmpty() ? isReply : message[QStringLiteral("method")].toString() == method)
            found.append(message);
    }
    return found;
}

bool c3ConfigureCppServer(const QString &logPath, const QString &modes)
{
    const QJsonObject server{{"command", QCoreApplication::applicationFilePath()},
                             {"args", QJsonArray{"--fake-lsp-c3", logPath, modes}}};
    const QString configDir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    return QDir().mkpath(configDir)
        && regression::writeBytes(configDir + QStringLiteral("/lsp-servers.json"),
                                  QJsonDocument(QJsonObject{{"c++", server}}).toJson());
}

namespace {

// One fake server and a client for it.
struct Harness {
    regression::TempDir dir;
    QString log = dir.filePath(QStringLiteral("server.log"));
    std::unique_ptr<LSPClient> client;

    bool start(const QString &modes)
    {
        client = std::make_unique<LSPClient>(QCoreApplication::applicationFilePath(),
                                             QStringList{"--fake-lsp-c3", log, modes});
        QSignalSpy ready(client.get(), &LSPClient::initialized);
        client->initialize(dir.path());
        return ready.count() > 0 || ready.wait(5000);
    }
};

// The client's reply to the server request with this id, or an empty object.
QJsonObject replyTo(const QString &log, const QJsonValue &id)
{
    for (const QJsonObject &r : c3Logged(log, QString()))
        if (r[QStringLiteral("id")] == id)
            return r;
    return QJsonObject();
}

// Fails the whole process if the GUI thread stops returning for this long.
class Watchdog
{
public:
    Watchdog(int seconds, const char *what)
        : m_thread([this, seconds, what] {
              for (int i = 0; i < seconds * 10 && !m_done; ++i)
                  std::this_thread::sleep_for(std::chrono::milliseconds(100));
              if (!m_done) {
                  std::fprintf(stderr, "FAIL: GUI thread blocked for %d s in %s\n", seconds, what);
                  std::_Exit(1);
              }
          })
    {
    }
    ~Watchdog()
    {
        m_done = true;
        m_thread.join();
    }

private:
    std::atomic<bool> m_done{false};
    std::thread m_thread;
};

} // namespace

void TestC3Lsp::cleanup()
{
    LSPManager::instance().stopAllServers();
}

// Bug 1: a server request that reuses a pending request's id took that
// request's slot; the hover result was the request's empty "result" and the
// real reply was dropped. Every request must be answered.
void TestC3Lsp::serverRequestsAreAnsweredNotTakenAsReplies()
{
    Harness h;
    QVERIFY(h.start(QStringLiteral("server-requests")));
    QSignalSpy hover(h.client.get(), &LSPClient::hoverResult);
    h.client->hover(QStringLiteral("file:///x.cpp"), 0, 0);
    QVERIFY(hover.wait(5000));
    QTest::qWait(200);  // a second, wrong emission would arrive by now
    QCOMPARE(hover.count(), 1);
    QCOMPARE(hover.first().first().toString(), QStringLiteral("REAL HOVER"));
    const QJsonValue hoverId = c3Logged(h.log, QStringLiteral("textDocument/hover")).value(0)[QStringLiteral("id")];
    QTRY_VERIFY_WITH_TIMEOUT(c3Logged(h.log, QString()).size() >= 4, 3000);
    const QJsonObject config = replyTo(h.log, hoverId);
    QCOMPARE(config[QStringLiteral("result")].toArray(), QJsonArray({QJsonValue::Null, QJsonValue::Null}));
    for (const QJsonValue &id : {QJsonValue("reg-1"), QJsonValue(1000)}) {
        const QJsonObject r = replyTo(h.log, id);
        QVERIFY2(r.contains(QStringLiteral("result")) && r[QStringLiteral("result")].isNull(),
                 qPrintable(QJsonDocument(r).toJson(QJsonDocument::Compact)));
        QVERIFY(!r.contains(QStringLiteral("error")));
    }
    const QJsonObject unknown = replyTo(h.log, 1001);
    QCOMPARE(unknown[QStringLiteral("error")][QStringLiteral("code")].toInt(), -32601);
    QVERIFY(!unknown.contains(QStringLiteral("result")));
    h.client->shutdown();
}

// Bug 4: writeMessage waited up to 30 s per message in waitForBytesWritten,
// so a server that stopped reading froze the GUI thread once its pipe filled.
void TestC3Lsp::writesNeverBlockOnADeafServer()
{
    Harness h;
    QVERIFY(h.start(QStringLiteral("deaf")));
    const QString text(1024 * 1024, QLatin1Char('x'));  // 16 pipe buffers per message
    QElapsedTimer timer;
    timer.start();
    {
        Watchdog watchdog(10, "LSPClient::writeMessage");
        for (int i = 0; i < 4; ++i)
            h.client->didOpen(QStringLiteral("file:///big%1.cpp").arg(i), QStringLiteral("cpp"), text);
    }
    QVERIFY2(timer.elapsed() < 2000, qPrintable(QStringLiteral("4 writes took %1 ms").arg(timer.elapsed())));
    QVERIFY(h.client->isRunning());  // 4 MiB pending is under the default cap
}

// Past the pending-write cap the server is taken to have stopped reading: it
// is killed and the user is told, instead of the buffer growing without end.
void TestC3Lsp::deafServerIsDisconnectedPastTheCap()
{
    struct LimitGuard {
        ~LimitGuard() { LSPClient::setPendingWriteLimitForTest(0); }
    } guard;
    LSPClient::setPendingWriteLimitForTest(2 * 1024 * 1024, 300);
    Harness h;
    QVERIFY(h.start(QStringLiteral("deaf")));
    QSignalSpy dropped(h.client.get(), &LSPClient::disconnected);
    const QString text(1024 * 1024, QLatin1Char('x'));
    for (int i = 0; i < 4; ++i)
        h.client->didOpen(QStringLiteral("file:///big%1.cpp").arg(i), QStringLiteral("cpp"), text);
    QCOMPARE(dropped.count(), 0);  // over the cap, but not yet stalled for 300 ms
    QTest::qWait(600);  // the pipe takes its first 64 KiB, then nothing
    h.client->didOpen(QStringLiteral("file:///more.cpp"), QStringLiteral("cpp"), text);
    QCOMPARE(dropped.count(), 1);
    QVERIFY(dropped.first().first().toString().contains(QStringLiteral("stopped reading")));
    QVERIFY(!h.client->isRunning());
    QVERIFY(!h.client->isInitialized());
}

// The cap was checked right after each write, when the whole new message is
// still pending, so a burst over the cap (reopening several large documents
// on a restarted server) dropped a server that was reading fine. Only a
// server that has taken nothing for a while is taken to have stopped.
void TestC3Lsp::readingServerSurvivesABurstOverTheCap()
{
    struct LimitGuard {
        ~LimitGuard() { LSPClient::setPendingWriteLimitForTest(0); }
    } guard;
    LSPClient::setPendingWriteLimitForTest(1024 * 1024, 300);
    Harness h;
    QVERIFY(h.start(QStringLiteral("none")));
    QSignalSpy dropped(h.client.get(), &LSPClient::disconnected);
    const QString text(3 * 1024 * 1024, QLatin1Char('x'));
    h.client->didOpen(QStringLiteral("file:///burst.cpp"), QStringLiteral("cpp"), text);
    QSignalSpy hover(h.client.get(), &LSPClient::hoverResult);
    h.client->hover(QStringLiteral("file:///burst.cpp"), 0, 0);
    QVERIFY2(hover.wait(5000), "the server's reply never came");
    QCOMPARE(dropped.count(), 0);
    QVERIFY(h.client->isRunning());
}

// Bug 6: startServer replaced a stopped client in m_clients without freeing
// it, so every restart of a crashed server leaked a client.
void TestC3Lsp::restartingAStoppedServerFreesTheOldClient()
{
    regression::TempDir dir;
    QVERIFY(c3ConfigureCppServer(dir.filePath(QStringLiteral("cpp.log")), QStringLiteral("exit-after-init")));
    LSPManager &manager = LSPManager::instance();
    QList<QPointer<LSPClient>> old;
    for (int round = 0; round < 5; ++round) {
        manager.startServer(QStringLiteral("c++"), dir.path());
        LSPClient *client = manager.clientForLanguage(QStringLiteral("c++"));
        QVERIFY(client);
        QVERIFY(!old.contains(client));
        QTRY_VERIFY_WITH_TIMEOUT(!client->isRunning(), 5000);  // the server exited
        old.append(client);
    }
    manager.startServer(QStringLiteral("c++"), dir.path());
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCoreApplication::processEvents();
    for (int i = 0; i < old.size(); ++i)
        QVERIFY2(old[i].isNull(), qPrintable(QStringLiteral("client %1 of %2 leaked").arg(i + 1).arg(old.size())));
    QVERIFY(manager.clientForLanguage(QStringLiteral("c++")));
}

int main(int argc, char *argv[])
{
    if (argc == 4 && qstrcmp(argv[1], "--fake-lsp-c3") == 0)
        return runC3FakeServer(QString::fromLocal8Bit(argv[2]), QString::fromLocal8Bit(argv[3]));
    QApplication app(argc, argv);
    isolateFromUserData();
    TestC3Lsp tc;
    return QTest::qExec(&tc, argc, argv) == 0 ? 0 : 1;
}
