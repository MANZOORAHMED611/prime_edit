// W2 suite (test_w2_npp_commands.h): C6, Find References. The request was
// sent but LSPClient::referencesResult had no listener, so Shift+F12 did
// nothing. The C3 fake language server answers textDocument/references with
// the Location[] in a file (its references=<file> mode).
#include "test_w2_npp_commands.h"

#include "core/document.h"
#include "core/lspclient.h"
#include "ui/searchresultspanel.h"

#include <QDockWidget>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardItemModel>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTreeView>
#include <QUrl>

#include <sys/stat.h>

using namespace w2;

namespace {

QString uriOf(const QString &path)
{
    return QUrl::fromLocalFile(path).toString(QUrl::FullyEncoded);
}

QJsonObject location(const QString &path, int line, int character)
{
    const QJsonObject at{{"line", line}, {"character", character}};
    return QJsonObject{{"uri", uriOf(path)}, {"range", QJsonObject{{"start", at}, {"end", at}}}};
}

// The fake as the C++ server, answering references with the array in refs.
bool configureCppServer(const regression::TempDir &dir, const QJsonArray &refs)
{
    const QString refsFile = dir.filePath(QStringLiteral("refs.json"));
    if (!regression::writeBytes(refsFile, QJsonDocument(refs).toJson()))
        return false;
    const QJsonArray args{"--fake-lsp-c3", dir.filePath(QStringLiteral("c++.log")),
                          QStringLiteral("references=") + refsFile};
    const QJsonObject config{{"c++", QJsonObject{{"command", QCoreApplication::applicationFilePath()},
                                                 {"args", args}}}};
    const QString configDir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    return QDir().mkpath(configDir)
        && regression::writeBytes(configDir + QStringLiteral("/lsp-servers.json"), QJsonDocument(config).toJson());
}

bool serverOpened(const regression::TempDir &dir)
{
    return regression::readBytes(dir.filePath(QStringLiteral("c++.log"))).contains("textDocument/didOpen");
}

QStandardItemModel *resultsModel(MainWindow &mw)
{
    auto *panel = mw.findChild<SearchResultsPanel *>();
    auto *tree = panel ? panel->findChild<QTreeView *>() : nullptr;
    return tree ? qobject_cast<QStandardItemModel *>(tree->model()) : nullptr;
}

int resultRows(MainWindow &mw)
{
    QStandardItemModel *model = resultsModel(mw);
    int rows = 0;
    for (int g = 0; model && g < model->rowCount(); ++g)
        rows += model->item(g)->rowCount();
    return rows;
}

// main.cpp (open, with an unsaved edit on line 2) and other.cpp (not open).
struct Fixture {
    regression::TempDir dir;
    QString root = dir.filePath(QStringLiteral("proj"));
    QString main = root + QStringLiteral("/main.cpp");
    QString other = root + QStringLiteral("/other.cpp");
    Fixture()
    {
        QDir().mkpath(root);
        regression::writeBytes(root + QStringLiteral("/compile_flags.txt"), "");
        regression::writeBytes(main, "int foo();\nint main() { return foo(); }\n");
        regression::writeBytes(other, "int foo() { return 1; }\nint bar() { return foo(); }\n");
    }
};

} // namespace

// C6: three locations give one "References to foo" group of three rows, each
// file:line with that line's text, from the open document (unsaved text
// included) or from disk; activating a row opens its file at the line.
void TestW2NppCommands::findReferencesListsEveryLocation()
{
    Fixture f;
    QVERIFY(configureCppServer(f.dir, QJsonArray{location(f.main, 0, 4), location(f.main, 1, 20),
                                                 location(f.other, 1, 19)}));
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *e = mw.openFile(f.main);
    QVERIFY(e);
    QTRY_VERIFY_WITH_TIMEOUT(serverOpened(f.dir), 5000);
    moveTo(e, int(e->toPlainText().indexOf(QStringLiteral("int main"))));
    typeText(e, QStringLiteral("/*x*/ "));
    moveTo(e, 5);  // inside "foo" on line 1
    QVERIFY(QMetaObject::invokeMethod(&mw, "findReferences", Qt::DirectConnection));
    QTRY_COMPARE_WITH_TIMEOUT(resultRows(mw), 3, 5000);

    QStandardItemModel *model = resultsModel(mw);
    QCOMPARE(model->rowCount(), 1);
    QStandardItem *group = model->item(0);
    QVERIFY2(group->text().contains(QStringLiteral("References to")) && group->text().contains(QStringLiteral("foo")),
             qPrintable(group->text()));
    QCOMPARE(group->child(0, 0)->text(), f.main + QStringLiteral(":1"));
    QCOMPARE(group->child(0, 1)->text(), QStringLiteral("int foo();"));
    QCOMPARE(group->child(1, 0)->text(), f.main + QStringLiteral(":2"));
    QCOMPARE(group->child(1, 1)->text(), QStringLiteral("/*x*/ int main() { return foo(); }"));
    QCOMPARE(group->child(2, 0)->text(), f.other + QStringLiteral(":2"));
    QCOMPARE(group->child(2, 1)->text(), QStringLiteral("int bar() { return foo(); }"));
    QVERIFY(mw.findChild<SearchResultsPanel *>()->parentWidget()->isVisible());

    auto *tree = mw.findChild<SearchResultsPanel *>()->findChild<QTreeView *>();
    emit tree->doubleClicked(model->indexFromItem(group->child(2, 0)));
    QVERIFY(mw.currentEditor() && mw.currentEditor()->document());
    QCOMPARE(mw.currentEditor()->document()->filePath(), f.other);
    QCOMPARE(mw.currentEditor()->currentLine(), 2);
}

// C6 (output gate, minor 1): a reference into a FIFO or a device. The 16 MiB
// guard read QFile::size(), which is 0 for both, so a FIFO with no writer
// blocked the GUI in open() and /dev/zero was read without bound. Only regular
// files are read: such a row is shown with no line text.
void TestW2NppCommands::findReferencesNeverReadsNonRegularFiles()
{
    Fixture f;
    const QString fifo = f.dir.filePath(QStringLiteral("pipe.cpp"));
    QCOMPARE(::mkfifo(QFile::encodeName(fifo).constData(), 0600), 0);
    const QString zero = QStringLiteral("/dev/zero");
    QVERIFY(configureCppServer(f.dir, QJsonArray{location(fifo, 0, 0), location(zero, 0, 0),
                                                 location(f.other, 0, 4)}));
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *e = mw.openFile(f.main);
    QVERIFY(e);
    QTRY_VERIFY_WITH_TIMEOUT(serverOpened(f.dir), 5000);
    moveTo(e, 5);
    QVERIFY(QMetaObject::invokeMethod(&mw, "findReferences", Qt::DirectConnection));
    QTRY_COMPARE_WITH_TIMEOUT(resultRows(mw), 3, 5000);
    QStandardItem *group = resultsModel(mw)->item(0);
    QCOMPARE(group->child(0, 0)->text(), fifo + QStringLiteral(":1"));
    QCOMPARE(group->child(0, 1)->text(), QString());
    QCOMPARE(group->child(1, 0)->text(), zero + QStringLiteral(":1"));
    QCOMPARE(group->child(1, 1)->text(), QString());
    QCOMPARE(group->child(2, 1)->text(), QStringLiteral("int foo() { return 1; }"));
}

// C6: an empty answer says so in the status bar.
void TestW2NppCommands::findReferencesWithNoneSaysSo()
{
    Fixture f;
    QVERIFY(configureCppServer(f.dir, QJsonArray{}));
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *e = mw.openFile(f.main);
    QVERIFY(e);
    QTRY_VERIFY_WITH_TIMEOUT(serverOpened(f.dir), 5000);
    moveTo(e, 5);
    QVERIFY(QMetaObject::invokeMethod(&mw, "findReferences", Qt::DirectConnection));
    QTRY_COMPARE_WITH_TIMEOUT(mw.statusBar()->currentMessage(), QStringLiteral("No references found"), 5000);
    QCOMPARE(resultRows(mw), 0);
}
