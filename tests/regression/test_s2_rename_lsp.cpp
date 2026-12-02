// T3, language and LSP (test_s2_rename.h, spec §3.4, Q2): an extension change
// re-detects the language and reopens the document once on the new
// language's server; a name-only change keeps the language (even one chosen
// by hand) and reopens it once on the same server. Counted through the E2
// fake language server, one log per language.
#include "test_s2_rename.h"

#include "core/lspclient.h"
#include "core/lspmanager.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

using namespace s2ui;
using s2rename::renameVia;

namespace {

// C and C++ each start the fake, logging to their own file.
bool configureServers(const QString &cLog, const QString &cppLog)
{
    const QString self = QCoreApplication::applicationFilePath();
    QJsonObject config;
    config[QStringLiteral("c")] = QJsonObject{
        {"command", self}, {"args", QJsonArray::fromStringList(e2ServerArgs(cLog, QStringLiteral("ok")))}};
    config[QStringLiteral("c++")] = QJsonObject{
        {"command", self}, {"args", QJsonArray::fromStringList(e2ServerArgs(cppLog, QStringLiteral("ok")))}};
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    return QDir().mkpath(dir)
        && regression::writeBytes(dir + QStringLiteral("/lsp-servers.json"), QJsonDocument(config).toJson());
}

int count(const QString &log, const char *method)
{
    int n = 0;
    for (const QByteArray &line : regression::readBytes(log).split('\n')) n += line == method ? 1 : 0;
    return n;
}

constexpr char kOpen[] = "textDocument/didOpen";
constexpr char kClose[] = "textDocument/didClose";

} // namespace

void TestS2Rename::extensionChangeRedetectsAndReopensOnce()
{
    regression::TempDir tmp;
    const QString cLog = tmp.filePath("c.log");
    const QString cppLog = tmp.filePath("cpp.log");
    QVERIFY(configureServers(cLog, cppLog));
    QVERIFY(makeFile(tmp.filePath("proj/compile_flags.txt"), "-std=c11\n"));
    QVERIFY(makeFile(tmp.filePath("proj/main.c"), "int main(void) { return 0; }\n"));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    Editor *editor = mw.openFile(tmp.filePath("proj/main.c"));
    QVERIFY(editor);
    QCOMPARE(editor->document()->language(), QStringLiteral("C"));
    QTRY_COMPARE_WITH_TIMEOUT(count(cLog, kOpen), 1, 10000);

    UiScript script;
    QVERIFY(renameVia(mw, script, tmp.filePath("proj/main.c"), QStringLiteral("main.cpp")));
    QTRY_COMPARE_WITH_TIMEOUT(editor->document()->filePath(), tmp.filePath("proj/main.cpp"), 5000);
    QCOMPARE(editor->document()->language(), QStringLiteral("C++"));
    QTRY_COMPARE_WITH_TIMEOUT(count(cppLog, kOpen), 1, 10000);
    QTest::qWait(800);  // anything more would be logged by now
    QCOMPARE(count(cLog, kClose), 1);
    QCOMPARE(count(cLog, kOpen), 1);
    QCOMPARE(count(cppLog, kOpen), 1);
    QCOMPARE(count(cppLog, kClose), 0);
    LSPManager::instance().stopAllServers();
}

void TestS2Rename::nameOnlyChangeKeepsLanguageAndReopensOnce()
{
    regression::TempDir tmp;
    const QString cLog = tmp.filePath("c.log");
    const QString cppLog = tmp.filePath("cpp.log");
    QVERIFY(configureServers(cLog, cppLog));
    QVERIFY(makeFile(tmp.filePath("proj/compile_flags.txt"), "-std=c++17\n"));
    QVERIFY(makeFile(tmp.filePath("proj/a.cpp"), "int main() {}\n"));
    QVERIFY(makeFile(tmp.filePath("proj/notes.txt"), "text\n"));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    Editor *editor = mw.openFile(tmp.filePath("proj/a.cpp"));
    QVERIFY(editor);
    QTRY_COMPARE_WITH_TIMEOUT(count(cppLog, kOpen), 1, 10000);

    UiScript script;
    QVERIFY(renameVia(mw, script, tmp.filePath("proj/a.cpp"), QStringLiteral("b.cpp")));
    QTRY_COMPARE_WITH_TIMEOUT(editor->document()->filePath(), tmp.filePath("proj/b.cpp"), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(count(cppLog, kOpen), 2, 10000);
    QTest::qWait(800);
    QCOMPARE(count(cppLog, kClose), 1);
    QCOMPARE(count(cppLog, kOpen), 2);
    QCOMPARE(editor->document()->language(), QStringLiteral("C++"));

    // A language chosen by hand survives a rename that keeps the extension.
    Editor *notes = mw.openFile(tmp.filePath("proj/notes.txt"));
    QVERIFY(notes);
    notes->document()->setLanguage(QStringLiteral("Markdown"));
    QVERIFY(renameVia(mw, script, tmp.filePath("proj/notes.txt"), QStringLiteral("memo.txt")));
    QTRY_COMPARE_WITH_TIMEOUT(notes->document()->filePath(), tmp.filePath("proj/memo.txt"), 5000);
    QCOMPARE(notes->document()->language(), QStringLiteral("Markdown"));
    LSPManager::instance().stopAllServers();
}
