// D3 suite (test_d3_lsp_remote.h): items 1-3, language servers through
// MainWindow, and main(). Item 4 is in test_d3_lsp_apply.cpp.
#include "test_d3_lsp_project.h"

#include "syntax/languagemanager.h"

#include <QMenu>
#include <QMenuBar>
#include <QStandardPaths>

using namespace d3;

QList<QJsonObject> d3::logged(const QString &logPath, const QString &method)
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

bool d3::configureServers(const QString &logDir, const QList<QPair<QString, QString>> &languages)
{
    QJsonObject config;
    for (const auto &[language, modes] : languages) {
        const QString log = logDir + QLatin1Char('/') + language + QStringLiteral(".log");
        config[language] = QJsonObject{{"command", QCoreApplication::applicationFilePath()},
                                       {"args", QJsonArray{"--fake-lsp-c3", log, modes}}};
    }
    const QString configDir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    return QDir().mkpath(configDir)
        && regression::writeBytes(configDir + QStringLiteral("/lsp-servers.json"), QJsonDocument(config).toJson());
}

namespace {

// Triggers Language > <letter>... > language, as a click on it does.
bool chooseLanguage(MainWindow &window, const QString &language)
{
    for (QAction *top : window.menuBar()->actions()) {
        if (!top->menu() || top->text().remove(QLatin1Char('&')) != QLatin1String("Language"))
            continue;
        for (QAction *letter : top->menu()->actions()) {
            if (!letter->menu())
                continue;
            for (QAction *action : letter->menu()->actions()) {
                if (action->text() == language) {
                    action->trigger();
                    return true;
                }
            }
        }
    }
    return false;
}

QStringList trustedRoots()
{
    return QSettings().value(QLatin1String(trustKey())).toStringList();
}

}  // namespace

void TestD3LspRemote::cleanup()
{
    LSPManager::instance().stopAllServers();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QSettings().remove(QLatin1String(trustKey()));
    QFile::remove(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation)
                  + QStringLiteral("/lsp-servers.json"));
}

// Item 1: rust-analyzer started on any .rs file, so opening a cloned crate ran
// its build.rs and proc macros. Declining leaves the file editable and
// serverless, and is not asked again for that root this session.
void TestD3LspRemote::codeRunningServerWaitsForConsent()
{
    Project p;
    p.write(QStringLiteral("Cargo.toml"), "[package]\nname = \"x\"\n");
    const QString rs = p.write(QStringLiteral("src/main.rs"), "fn main() {}\n");
    const QString lib = p.write(QStringLiteral("src/lib.rs"), "pub fn f() {}\n");
    QVERIFY(configureServers(p.dir.path(), {{QStringLiteral("rust"), QStringLiteral("none")}}));
    BoxAnswerer answerer({QStringLiteral("Not Now")});
    p.window->show();
    Editor *editor = p.window->openFile(rs);
    QVERIFY(editor);
    QTest::qWait(1500);
    QVERIFY2(logged(p.log(QStringLiteral("rust")), QStringLiteral("initialize")).isEmpty(),
             "the Rust server started before the user agreed");
    QCOMPARE(answerer.texts().size(), 1);
    QVERIFY2(answerer.texts().constFirst().contains(p.root), qPrintable(answerer.texts().constFirst()));
    editor->setCursorPosition(0);
    editor->insertText(QStringLiteral("// "));
    QCOMPARE(editor->rawText(), QStringLiteral("// fn main() {}\n"));
    QVERIFY(p.window->openFile(lib));
    QTest::qWait(800);
    QCOMPARE(answerer.texts().size(), 1);
    QVERIFY(logged(p.log(QStringLiteral("rust")), QStringLiteral("initialize")).isEmpty());
    QVERIFY(trustedRoots().isEmpty());
}

// Item 1: agreeing starts the server, and is remembered for that root: not
// asked again for another file there, nor after a restart; another root asks.
void TestD3LspRemote::trustIsAskedOncePerRootAndRemembered()
{
    Project p;
    p.write(QStringLiteral("Cargo.toml"), "[package]\nname = \"x\"\n");
    const QString a = p.write(QStringLiteral("src/a.rs"), "fn a() {}\n");
    const QString b = p.write(QStringLiteral("src/b.rs"), "fn b() {}\n");
    p.write(QStringLiteral("other/Cargo.toml"), "[package]\nname = \"y\"\n");
    const QString c = p.write(QStringLiteral("other/c.rs"), "fn c() {}\n");
    const QString rust = QStringLiteral("rust");
    QVERIFY(configureServers(p.dir.path(), {{rust, QStringLiteral("none")}}));
    BoxAnswerer answerer({QStringLiteral("Start")});
    p.window->show();
    QVERIFY(p.window->openFile(a));
    QTRY_COMPARE_WITH_TIMEOUT(p.count(rust, QStringLiteral("textDocument/didOpen"), a), 1, 5000);
    QCOMPARE(answerer.texts().size(), 1);
    QCOMPARE(trustedRoots(), QStringList{p.root});
    QVERIFY(p.window->openFile(b));
    QTRY_COMPARE_WITH_TIMEOUT(p.count(rust, QStringLiteral("textDocument/didOpen"), b), 1, 5000);
    QCOMPARE(answerer.texts().size(), 1);
    QVERIFY(p.window->openFile(c));
    QTRY_COMPARE_WITH_TIMEOUT(answerer.texts().size(), 2, 5000);
    QVERIFY(answerer.texts().constLast().contains(p.root + QStringLiteral("/other")));

    // A restart: a new window and server, the stored trust still holds.
    p.window.reset();
    LSPManager::instance().stopAllServers();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    p.window = std::make_unique<MainWindow>();
    p.window->show();
    QVERIFY(p.window->openFile(a));
    QTRY_COMPARE_WITH_TIMEOUT(p.count(rust, QStringLiteral("textDocument/didOpen"), a), 2, 5000);
    QCOMPARE(answerer.texts().size(), 2);
}

// Item 2: Language > Python left a C++ document open on clangd and never
// told the Python server; choosing a language with no server closed nothing.
void TestD3LspRemote::languageMenuMovesDocumentToTheNewServer()
{
    Project p;
    p.write(QStringLiteral("compile_flags.txt"), "");
    const QString a = p.write(QStringLiteral("a.cpp"), "int a;\n");
    const QString cpp = QStringLiteral("c++"), py = QStringLiteral("python");
    QVERIFY(configureServers(p.dir.path(), {{cpp, QStringLiteral("none")}, {py, QStringLiteral("none")}}));
    QSettings().setValue(QLatin1String(trustKey()), QStringList{p.root});
    BoxAnswerer answerer({QStringLiteral("Start")});
    p.window->show();
    QVERIFY(p.window->openFile(a));
    QTRY_COMPARE_WITH_TIMEOUT(p.count(cpp, QStringLiteral("textDocument/didOpen"), a), 1, 5000);

    QVERIFY(chooseLanguage(*p.window, QStringLiteral("Python")));
    QTRY_COMPARE_WITH_TIMEOUT(p.count(cpp, QStringLiteral("textDocument/didClose"), a), 1, 5000);
    QTRY_COMPARE_WITH_TIMEOUT(p.count(py, QStringLiteral("textDocument/didOpen"), a), 1, 5000);
    const QJsonObject opened = logged(p.log(py), QStringLiteral("textDocument/didOpen")).constLast();
    QCOMPARE(opened["params"]["textDocument"]["languageId"].toString(), py);

    QVERIFY(chooseLanguage(*p.window, QStringLiteral("INI")));
    QTRY_COMPARE_WITH_TIMEOUT(p.count(py, QStringLiteral("textDocument/didClose"), a), 1, 5000);
    QCOMPARE(p.count(cpp, QStringLiteral("textDocument/didOpen"), a), 1);
}

void TestD3LspRemote::headersAreCpp_data()
{
    QTest::addColumn<QString>("file");
    QTest::addColumn<QString>("language");
    for (const char *ext : {"h", "hh", "hpp", "hxx", "cpp", "cxx", "cc"})
        QTest::newRow(ext) << QStringLiteral("x.") + QLatin1String(ext) << QStringLiteral("C++");
    for (const char *ext : {"c", "lex"})
        QTest::newRow(ext) << QStringLiteral("x.") + QLatin1String(ext) << QStringLiteral("C");
}

// Item 3: Notepad++'s langs.xml: C is "c lex", C++ includes "h hh hpp hxx".
void TestD3LspRemote::headersAreCpp()
{
    QFETCH(QString, file);
    QFETCH(QString, language);
    QCOMPARE(LanguageManager::instance().detectLanguage(file, QString()), language);
}

// Item 3: a header in a C++ project goes to the C++ server as "cpp".
void TestD3LspRemote::headerReachesTheCppServer()
{
    Project p;
    p.write(QStringLiteral("compile_flags.txt"), "");
    const QString h = p.write(QStringLiteral("foo.h"), "class Foo {};\n");
    const QString cpp = QStringLiteral("c++");
    QVERIFY(configureServers(p.dir.path(), {{cpp, QStringLiteral("none")}, {QStringLiteral("c"), QStringLiteral("none")}}));
    p.window->show();
    QVERIFY(p.window->openFile(h));
    QTRY_COMPARE_WITH_TIMEOUT(p.count(cpp, QStringLiteral("textDocument/didOpen"), h), 1, 5000);
    const QJsonObject opened = logged(p.log(cpp), QStringLiteral("textDocument/didOpen")).constLast();
    QCOMPARE(opened["params"]["textDocument"]["languageId"].toString(), QStringLiteral("cpp"));
    QCOMPARE(p.count(QStringLiteral("c"), QStringLiteral("textDocument/didOpen"), h), 0);
}

int main(int argc, char *argv[])
{
    if (argc == 4 && qstrcmp(argv[1], "--fake-lsp-c3") == 0)
        return runC3FakeServer(QString::fromLocal8Bit(argv[2]), QString::fromLocal8Bit(argv[3]));
    QApplication app(argc, argv);
    isolateFromUserData();
    TestD3LspRemote tc;
    return QTest::qExec(&tc, argc, argv) == 0 ? 0 : 1;
}
