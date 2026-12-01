// S3 suite, third part: a language server starts only inside a project (owner
// decision, Mohammed, 2026-11-29, spec 2026-11-28-scintilla-migration). Without
// a compile database clangd fills a loose file with false errors, so a C++ file
// gets a server only when clangd 14's own lookup would find one: in the file's
// directory or any parent, compile_commands.json, build/compile_commands.json
// or compile_flags.txt. A server with no marker list starts anywhere, as before.
#include "support.h"
#include "test_s3_lsp.h"

#include "core/document.h"
#include "core/lspmanager.h"
#include "ui/editor.h"
#include "ui/mainwindow.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSettings>
#include <QStandardPaths>

QList<QJsonObject> loggedMessages(const QString &logPath, const QString &method)
{
    QList<QJsonObject> found;
    const QList<QByteArray> lines = regression::readBytes(logPath).split('\n');
    for (const QByteArray &line : lines) {
        const QJsonObject message = QJsonDocument::fromJson(line).object();
        if (!line.isEmpty() && message[QStringLiteral("method")].toString() == method)
            found.append(message);
    }
    return found;
}

void trustProjectRoot(const QString &root)
{
    QSettings().setValue(QStringLiteral("lsp/trustedProjectRoots"), QStringList{root});
}

bool configureFakeServers(const QString &cppLog, const QString &pythonLog)
{
    auto server = [](const QString &log) {
        return QJsonObject{{"command", QCoreApplication::applicationFilePath()},
                           {"args", QJsonArray{"--fake-lsp", log, "{\"openClose\":true,\"change\":2}"}}};
    };
    const QString configDir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    const QJsonObject config{{"c++", server(cppLog)}, {"python", server(pythonLog)}};
    return QDir().mkpath(configDir)
        && regression::writeBytes(configDir + QStringLiteral("/lsp-servers.json"), QJsonDocument(config).toJson());
}

namespace {

QStringList openedUris(const QString &log)
{
    QStringList uris;
    for (const QJsonObject &m : loggedMessages(log, QStringLiteral("textDocument/didOpen")))
        uris << m["params"]["textDocument"]["uri"].toString();
    return uris;
}

// Writes a file, making its parent directories first. A path ending in '/'
// is made a directory instead.
bool writeTree(const QString &path, const QByteArray &bytes)
{
    if (path.endsWith(QLatin1Char('/'))) return QDir().mkpath(path);
    return QDir().mkpath(QFileInfo(path).absolutePath()) && regression::writeBytes(path, bytes);
}

QString uriOf(const QString &path)
{
    return QStringLiteral("file://") + path;
}

} // namespace

void TestS3Lsp::cppServerStartsOnlyInsideProject_data()
{
    QTest::addColumn<QString>("marker");
    QTest::addColumn<QString>("file");
    QTest::addColumn<bool>("opens");
    QTest::newRow("no marker") << QString() << "a.cpp" << false;
    QTest::newRow("compile_commands.json beside") << "compile_commands.json" << "a.cpp" << true;
    QTest::newRow("marker in a parent") << "compile_commands.json" << "src/deep/a.cpp" << true;
    QTest::newRow("compile_flags.txt beside") << "compile_flags.txt" << "a.cpp" << true;
    QTest::newRow("build/compile_commands.json in a parent") << "build/compile_commands.json" << "src/a.cpp"
                                                             << true;
    // clangd 14 does not read build/compile_flags.txt, so neither does the editor.
    QTest::newRow("build/compile_flags.txt is no marker") << "build/compile_flags.txt" << "a.cpp" << false;
    // clangd reads the marker as a file; a directory of that name is none.
    QTest::newRow("compile_flags.txt is a directory") << "compile_flags.txt/" << "a.cpp" << false;
}

// The sentinel sits in a project of its own, so it always opens. Its didOpen
// follows the target's on the one server pipe, so once the sentinel's is logged
// the target's would be too, had it been sent.
void TestS3Lsp::cppServerStartsOnlyInsideProject()
{
    QFETCH(QString, marker);
    QFETCH(QString, file);
    QFETCH(bool, opens);
    LSPManager::instance().stopAllServers();
    regression::TempDir dir, sentinelDir;
    const QString log = sentinelDir.filePath(QStringLiteral("cpp.log"));
    QVERIFY(configureFakeServers(log, sentinelDir.filePath(QStringLiteral("python.log"))));
    QVERIFY(marker.isEmpty() || writeTree(dir.filePath(marker), ""));
    const QString target = dir.filePath(file), sentinel = sentinelDir.filePath(QStringLiteral("sentinel.cpp"));
    QVERIFY(writeTree(target, "int target;\n") && writeTree(sentinel, "int sentinel;\n"));
    QVERIFY(writeTree(sentinelDir.filePath(QStringLiteral("compile_flags.txt")), ""));
    MainWindow window;
    window.show();
    Editor *eTarget = window.openFile(target);
    QVERIFY(eTarget);
    const bool started = LSPManager::instance().clientForLanguage(eTarget->document()->language()) != nullptr;
    QCOMPARE(started, opens);
    QVERIFY(window.openFile(sentinel));
    QTRY_VERIFY_WITH_TIMEOUT(openedUris(log).contains(uriOf(sentinel)), 5000);
    QCOMPARE(openedUris(log).contains(uriOf(target)), opens);
    LSPManager::instance().stopAllServers();
}

// Python's server has no marker list: a loose file still gets it, once its
// folder is trusted (D3: a server that can run project code asks first).
void TestS3Lsp::serverWithoutMarkersStartsAnywhere()
{
    LSPManager::instance().stopAllServers();
    regression::TempDir dir;
    trustProjectRoot(dir.path());
    const QString pyLog = dir.filePath(QStringLiteral("python.log"));
    QVERIFY(configureFakeServers(dir.filePath(QStringLiteral("cpp.log")), pyLog));
    const QString loose = dir.filePath(QStringLiteral("loose.py"));
    QVERIFY(regression::writeBytes(loose, "value = 1\n"));
    MainWindow window;
    window.show();
    QVERIFY(window.openFile(loose));
    QTRY_VERIFY_WITH_TIMEOUT(openedUris(pyLog).contains(uriOf(loose)), 5000);
    LSPManager::instance().stopAllServers();
}
