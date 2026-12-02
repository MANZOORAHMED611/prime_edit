// E2 suite: LSP client and manager bugs QA found on 1.1.6 (test_e2_lsp.h).
//   initialize error  an error reply was taken as success: initialized and
//                     requests followed, and the user saw nothing
//   exit in init      a server that exited during initialize was silent
//   exit deadline     each unresponsive server held the GUI 2 s at exit,
//                     one after another
//   stderr            never read: Qt buffered all of it (300 MB of stderr
//                     raised RSS by 368 MB)
#include "support.h"
#include "test_e2_lsp.h"

#include "core/lspclient.h"
#include "core/lspmanager.h"

#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QStandardPaths>

namespace {

QStringList loggedMethods(const QString &logPath)
{
    QStringList methods;
    for (const QByteArray &line : regression::readBytes(logPath).split('\n'))
        if (!line.isEmpty())
            methods << QString::fromUtf8(line);
    return methods;
}

qint64 rssKiB()
{
    QFile status(QStringLiteral("/proc/self/status"));
    if (!status.open(QIODevice::ReadOnly))
        return -1;
    for (const QByteArray &line : status.readAll().split('\n'))
        if (line.startsWith("VmRSS:"))
            return line.mid(6).trimmed().split(' ').first().toLongLong();
    return -1;
}

} // namespace

bool e2ConfigureServers(const QStringList &languages, const QString &command, const QStringList &args)
{
    QJsonObject config;
    for (const QString &language : languages)
        config[language] = QJsonObject{{"command", command}, {"args", QJsonArray::fromStringList(args)}};
    const QString configDir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    return QDir().mkpath(configDir)
        && regression::writeBytes(configDir + QStringLiteral("/lsp-servers.json"), QJsonDocument(config).toJson());
}

void TestE2Lsp::cleanup()
{
    LSPManager::instance().stopAllServers();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
}

// The user is told (errorOccurred, and disconnected, which the bridge shows),
// and the server is sent nothing after initialize.
void TestE2Lsp::initializeErrorIsReportedAndNothingMoreIsSent()
{
    regression::TempDir dir;
    const QString log = dir.filePath(QStringLiteral("server.log"));
    LSPClient client(QCoreApplication::applicationFilePath(), e2ServerArgs(log, QStringLiteral("initerror")));
    QSignalSpy errors(&client, &LSPClient::errorOccurred);
    QSignalSpy disconnected(&client, &LSPClient::disconnected);
    QSignalSpy ready(&client, &LSPClient::initialized);
    client.initialize(dir.path());
    QTRY_VERIFY_WITH_TIMEOUT(errors.count() > 0, 5000);
    QVERIFY2(errors.first().first().toString().contains(QStringLiteral("boom")),
             qPrintable(errors.first().first().toString()));
    QCOMPARE(disconnected.count(), 1);
    client.hover(QStringLiteral("file:///x.cpp"), 0, 0);
    QTest::qWait(300);  // anything sent would be logged by now
    QCOMPARE(ready.count(), 0);
    QVERIFY(!client.isInitialized());
    QCOMPARE(loggedMethods(log), QStringList{QStringLiteral("initialize")});
}

void TestE2Lsp::serverExitingDuringInitializeIsReported()
{
    regression::TempDir dir;
    const QString log = dir.filePath(QStringLiteral("server.log"));
    LSPClient client(QCoreApplication::applicationFilePath(), e2ServerArgs(log, QStringLiteral("exitinit")));
    QSignalSpy errors(&client, &LSPClient::errorOccurred);
    QSignalSpy disconnected(&client, &LSPClient::disconnected);
    client.initialize(dir.path());
    QTRY_VERIFY_WITH_TIMEOUT(errors.count() > 0, 5000);
    QVERIFY2(errors.first().first().toString().contains(QStringLiteral("exited")),
             qPrintable(errors.first().first().toString()));
    QCOMPARE(disconnected.count(), 1);
    QVERIFY(!client.isInitialized());
    QVERIFY(!client.isRunning());
}

// Two servers that never answer shutdown: one shared 2 s deadline, not 2 s each.
void TestE2Lsp::unresponsiveServersShareOneExitDeadline()
{
    regression::TempDir dir;
    const QString log = dir.filePath(QStringLiteral("server.log"));
    const QStringList languages{QStringLiteral("e2a"), QStringLiteral("e2b")};
    QVERIFY(e2ConfigureServers(languages, QCoreApplication::applicationFilePath(),
                               e2ServerArgs(log, QStringLiteral("noshutdown"))));
    LSPManager &manager = LSPManager::instance();
    QSignalSpy started(&manager, &LSPManager::serverStarted);
    for (const QString &language : languages)
        manager.startServer(language, dir.path());
    QTRY_COMPARE_WITH_TIMEOUT(started.count(), 2, 10000);

    QElapsedTimer timer;
    timer.start();
    manager.stopAllServers();
    const qint64 elapsed = timer.elapsed();
    qInfo("stopAllServers with two unresponsive servers took %lld ms", elapsed);
    QVERIFY2(elapsed < 2500, qPrintable(QStringLiteral("%1 ms").arg(elapsed)));
    for (const QString &language : languages)
        QVERIFY(!manager.clientForLanguage(language));
    QCOMPARE(loggedMethods(log).count(QStringLiteral("shutdown")), 2);
}

// 256 MiB on stderr before the initialize answer: memory stays bounded.
void TestE2Lsp::stderrFloodDoesNotGrowMemory()
{
    regression::TempDir dir;
    const QString log = dir.filePath(QStringLiteral("server.log"));
    LSPClient client(QCoreApplication::applicationFilePath(),
                     e2ServerArgs(log, QStringLiteral("stderrflood=256")));
    QSignalSpy ready(&client, &LSPClient::initialized);
    const qint64 before = rssKiB();
    client.initialize(dir.path());
    QVERIFY(ready.count() > 0 || ready.wait(60000));
    QTest::qWait(300);  // whatever stderr is still in the pipe is read by now
    const qint64 grewKiB = rssKiB() - before;
    qInfo("RSS grew by %lld KiB while the server wrote 256 MiB to stderr", grewKiB);
    // ASan keeps up to 256 MB of freed blocks in quarantine, which RSS counts
    // as growth: there only the drain itself runs (the Release run checks
    // the bound). The rest of the suite keeps ASan's default quarantine.
#if defined(__SANITIZE_ADDRESS__)
    qInfo("RSS bound not checked: AddressSanitizer build");
#else
    QVERIFY2(grewKiB < 64 * 1024, qPrintable(QStringLiteral("RSS +%1 KiB").arg(grewKiB)));
#endif
    client.shutdown();
}

int main(int argc, char *argv[])
{
    if (argc == 4 && qstrcmp(argv[1], "--fake-lsp-e2") == 0)
        return runE2FakeServer(QString::fromLocal8Bit(argv[2]), QString::fromLocal8Bit(argv[3]));
    QApplication app(argc, argv);
    isolateFromUserData();
    TestE2Lsp tc;
    return QTest::qExec(&tc, argc, argv) == 0 ? 0 : 1;
}
