// A1 bug 2: a malformed Content-Length from a language server froze the editor.
// LSPClient::onReadyRead parsed the length as int: a negative value made
// m_buffer.remove() a no-op inside while(true) on the GUI thread, and
// 2147483647 overflowed `messageStart + contentLength` into the same spin.
//
// The suite binary is also the fake server (--fake-lsp-framing <case>): it
// writes one malformed header, then a valid initialize response. The chosen
// policy is to discard a malformed header and keep reading, so the client must
// stay responsive and still handle the valid message. A watchdog thread turns
// a frozen GUI thread into a test failure instead of a ctest timeout.
#include "support.h"

#include "core/lspclient.h"

#include <QSignalSpy>
#include <QTimer>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <thread>

#include <unistd.h>

namespace {

const char kFakeServerFlag[] = "--fake-lsp-framing";

QByteArray frame(const QByteArray &body)
{
    return "Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body;
}

// The bytes the fake writes before its valid reply, one entry per test row.
QByteArray badHeaderFor(const QByteArray &name)
{
    if (name == "negative")
        return "Content-Length: -100\r\n\r\n";
    if (name == "int-max")
        return "Content-Length: 2147483647\r\n\r\n";
    if (name == "beyond-int64")
        return "Content-Length: 99999999999999999999999\r\n\r\n";
    if (name == "over-cap")  // 64 MiB + 1, never followed by a body
        return "Content-Length: 67108865\r\n\r\n";
    if (name == "non-numeric")
        return "Content-Length: twelve\r\n\r\n";
    if (name == "zero")
        return "Content-Length: 0\r\n\r\n";
    if (name == "oversized-header")
        return "X-Junk: " + QByteArray(70 * 1024, 'x') + "\r\n\r\n";
    if (name == "drop-with-body")  // a dropped header whose body still arrives
        return "Content-Length: -5\r\n\r\n{\"x\":1}";
    if (name == "stray-log-no-newline" || name == "stray-log-same-read")
        return "server starting";
    if (name == "junk-70k-same-read")
        return QByteArray(70 * 1024, 'j');
    if (name == "all")
        return badHeaderFor("negative") + badHeaderFor("int-max") + badHeaderFor("over-cap")
             + badHeaderFor("non-numeric") + badHeaderFor("beyond-int64");
    return QByteArray();
}

void writeAll(const QByteArray &bytes)
{
    std::fwrite(bytes.constData(), 1, size_t(bytes.size()), stdout);
    std::fflush(stdout);
}

// Fake server: bad bytes, a pause so they arrive as their own read (except
// the *-same-read cases), the valid reply to the client's first request (id 1,
// initialize), a diagnostics notification proving later messages still frame
// correctly, then wait for exit.
int runFakeServer(const QByteArray &caseName)
{
    const QByteArray init = frame(R"({"jsonrpc":"2.0","id":1,"result":{"capabilities":{}}})");
    if (caseName.endsWith("same-read")) {
        writeAll(badHeaderFor(caseName) + init);
    } else {
        writeAll(badHeaderFor(caseName));
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        writeAll(init);
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    writeAll(frame(R"({"jsonrpc":"2.0","method":"textDocument/publishDiagnostics",)"
                   R"("params":{"uri":"file:///x","diagnostics":[]}})"));
    std::string input;
    char chunk[4096];
    ssize_t n;
    while (input.find("\"exit\"") == std::string::npos && (n = ::read(STDIN_FILENO, chunk, sizeof chunk)) > 0)
        input.append(chunk, size_t(n));
    return 0;
}

// Fails the whole process if the GUI thread stops returning to the event loop.
class Watchdog
{
public:
    explicit Watchdog(int seconds)
        : m_thread([this, seconds] {
              for (int i = 0; i < seconds * 10 && !m_done; ++i)
                  std::this_thread::sleep_for(std::chrono::milliseconds(100));
              if (!m_done) {
                  std::fprintf(stderr, "FAIL: GUI thread frozen for %d s in LSPClient::onReadyRead\n", seconds);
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

class TestA1LspFraming : public QObject
{
    Q_OBJECT

private slots:
    void malformedLengthIsSkipped_data();
    void malformedLengthIsSkipped();
};

void TestA1LspFraming::malformedLengthIsSkipped_data()
{
    QTest::addColumn<QByteArray>("caseName");
    for (const char *name : {"negative", "int-max", "beyond-int64", "over-cap", "non-numeric", "zero",
                             "oversized-header", "drop-with-body", "stray-log-no-newline",
                             "stray-log-same-read", "junk-70k-same-read", "all"})
        QTest::newRow(name) << QByteArray(name);
}

void TestA1LspFraming::malformedLengthIsSkipped()
{
    QFETCH(QByteArray, caseName);
    Watchdog watchdog(15);
    auto client = std::make_unique<LSPClient>(QCoreApplication::applicationFilePath(),
                                              QStringList{kFakeServerFlag, QString::fromLatin1(caseName)});
    QSignalSpy ready(client.get(), &LSPClient::initialized);
    QSignalSpy diagnostics(client.get(), &LSPClient::diagnosticsPublished);
    int ticks = 0;
    QTimer ticker;
    connect(&ticker, &QTimer::timeout, [&ticks] { ++ticks; });
    ticker.start(10);

    client->initialize(QDir::tempPath());
    QVERIFY2(ready.count() > 0 || ready.wait(5000), "valid message after the bad header was not handled");
    QVERIFY(client->isInitialized());
    QVERIFY2(diagnostics.count() > 0 || diagnostics.wait(5000), "the message after the reply was lost");
    QTest::qWait(100);
    QVERIFY2(ticks > 5, qPrintable(QStringLiteral("event loop ran only %1 ticks").arg(ticks)));
    client->shutdown();
}

int main(int argc, char *argv[])
{
    if (argc == 3 && std::strcmp(argv[1], kFakeServerFlag) == 0)
        return runFakeServer(QByteArray(argv[2]));
    QApplication app(argc, argv);
    isolateFromUserData();
    TestA1LspFraming tc;
    return QTest::qExec(&tc, argc, argv) == 0 ? 0 : 1;
}

#include "test_a1_lsp_framing.moc"
