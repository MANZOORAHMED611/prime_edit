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

// The visible consent box whose text names folder, or null.
QMessageBox *boxFor(const QString &folder)
{
    for (QWidget *w : QApplication::topLevelWidgets())
        if (auto *box = qobject_cast<QMessageBox *>(w); box && box->isVisible() && box->text().contains(folder))
            return box;
    return nullptr;
}

// Clicks the box's button whose text is label.
bool clickButton(QMessageBox *box, const QString &label)
{
    for (QAbstractButton *b : box ? box->buttons() : QList<QAbstractButton *>())
        if (b->text().remove(QLatin1Char('&')) == label) {
            b->click();
            return true;
        }
    return false;
}

// The rootUri of every initialize the fake logged.
QStringList initializedRoots(const QString &log)
{
    QStringList roots;
    for (const QJsonObject &m : logged(log, QStringLiteral("initialize")))
        roots << m["params"]["rootUri"].toString();
    return roots;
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

// Output gate round 1 (B1, Umar's repro): the server was started with the
// current tab's folder as its workspace. Trusting "good" while a tab of the
// untrusted "evil" project was current gave rust-analyzer rootUri .../evil/src.
// A server now starts with the trust root of the document it is for, one per
// root, and a document under an untrusted root never reaches another root's
// server.
void TestD3LspRemote::serverRootIsTheTrustedRoot()
{
    Project p;
    p.write(QStringLiteral("good/Cargo.toml"), "[package]\nname = \"g\"\n");
    const QString a = p.write(QStringLiteral("good/src/a.rs"), "fn a() {}\n");
    p.write(QStringLiteral("evil/Cargo.toml"), "[package]\nname = \"e\"\n");
    const QString b = p.write(QStringLiteral("evil/src/b.rs"), "fn b() {}\n");
    const QString rust = QStringLiteral("rust");
    const QString good = p.root + QStringLiteral("/good"), evil = p.root + QStringLiteral("/evil");
    QVERIFY(configureServers(p.dir.path(), {{rust, QStringLiteral("none")}}));
    p.window->show();
    QVERIFY(p.window->openFile(a));
    QVERIFY(p.window->openFile(b));  // current tab; e.g. a forwarded launch
    QTRY_VERIFY_WITH_TIMEOUT(boxFor(good) && boxFor(evil), 3000);
    QVERIFY(clickButton(boxFor(good), QStringLiteral("Start Server")));
    QTRY_COMPARE_WITH_TIMEOUT(p.count(rust, QStringLiteral("textDocument/didOpen"), a), 1, 5000);
    QCOMPARE(initializedRoots(p.log(rust)), QStringList{uriOf(good)});
    QTest::qWait(300);
    QCOMPARE(p.count(rust, QStringLiteral("textDocument/didOpen"), b), 0);  // evil is not trusted

    // Trusting evil too starts a second server, rooted there.
    QVERIFY(clickButton(boxFor(evil), QStringLiteral("Start Server")));
    QTRY_COMPARE_WITH_TIMEOUT(p.count(rust, QStringLiteral("textDocument/didOpen"), b), 1, 5000);
    QCOMPARE(initializedRoots(p.log(rust)), (QStringList{uriOf(good), uriOf(evil)}));
    QCOMPARE(p.count(rust, QStringLiteral("textDocument/didOpen"), a), 1);
}

// Output gate round 1 (m2): a stray project file in $HOME (~/package.json)
// made the whole home folder the project to trust. $HOME and / are never a
// project root; the file's own folder is asked about instead.
void TestD3LspRemote::homeIsNeverTheProjectRoot()
{
    Project p;  // under the suite's TMPDIR, inside $HOME
    QVERIFY2(p.root.startsWith(QDir::homePath() + QLatin1Char('/')), qPrintable(p.root));
    const QString stray = QDir::homePath() + QStringLiteral("/package.json");
    QVERIFY(regression::writeBytes(stray, "{}\n"));
    const QString js = p.write(QStringLiteral("sub/a.js"), "let a;\n");
    QVERIFY(configureServers(p.dir.path(), {{QStringLiteral("javascript"), QStringLiteral("none")}}));
    BoxAnswerer answerer({QStringLiteral("Not Now")});
    p.window->show();
    QVERIFY(p.window->openFile(js));
    QTRY_COMPARE_WITH_TIMEOUT(answerer.texts().size(), 1, 3000);
    QFile::remove(stray);
    QVERIFY2(answerer.texts().constFirst().contains(p.root + QStringLiteral("/sub?")),
             qPrintable(answerer.texts().constFirst()));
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
