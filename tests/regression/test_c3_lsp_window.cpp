// C3 suite, second part: the LSP bugs seen through MainWindow (test_c3_lsp.h).
// Each test configures the fake as the C++ server and opens files in a C++
// project (a compile_flags.txt beside them), so the bridge starts it.
#include "support.h"
#include "test_c3_lsp.h"

#include "core/document.h"
#include "core/lspclient.h"
#include "core/lspmanager.h"
#include "ui/editor.h"
#include "ui/editorids.h"
#include "ui/lspbridge.h"
#include "ui/mainwindow.h"
#include "ui/notificationbar.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QUrl>

namespace {

QString uriOf(const QString &path)
{
    return QUrl::fromLocalFile(path).toString(QUrl::FullyEncoded);
}

QJsonObject textEdit(int line, int from, int to, const QString &text)
{
    return QJsonObject{{"range", QJsonObject{{"start", QJsonObject{{"line", line}, {"character", from}}},
                                             {"end", QJsonObject{{"line", line}, {"character", to}}}}},
                       {"newText", text}};
}

QJsonObject documentEdit(const QString &uri, const QJsonValue &version, const QJsonArray &edits)
{
    return QJsonObject{{"textDocument", QJsonObject{{"uri", uri}, {"version", version}}}, {"edits", edits}};
}

// A C++ project with the fake configured for it; open() waits for didOpen.
struct Project {
    regression::TempDir dir;
    QString root;
    QString log = dir.filePath(QStringLiteral("cpp.log"));
    MainWindow window;

    explicit Project(const QString &subdir = QString())
        : root(subdir.isEmpty() ? dir.path() : dir.filePath(subdir))
    {
        QDir().mkpath(root);
        regression::writeBytes(root + QStringLiteral("/compile_flags.txt"), "");
    }
    bool configure(const QString &modes) { return c3ConfigureCppServer(log, modes); }
    QString write(const QString &name, const QByteArray &bytes)
    {
        const QString path = root + QLatin1Char('/') + name;
        return regression::writeBytes(path, bytes) ? path : QString();
    }
    int opened(const QString &path) const
    {
        int count = 0;
        for (const QJsonObject &m : c3Logged(log, QStringLiteral("textDocument/didOpen")))
            count += m["params"]["textDocument"]["uri"].toString() == uriOf(path);
        return count;
    }
    Editor *open(const QString &path)
    {
        Editor *editor = window.openFile(path);
        if (!editor || !QTest::qWaitFor([&] { return opened(path) > 0; }, 5000))
            return nullptr;
        return editor;
    }
    LSPClient *client() { return LSPManager::instance().clientForLanguage(QStringLiteral("c++")); }
    Editor *editorFor(const QString &path) const
    {
        for (Editor *e : window.allEditors())
            if (e->document() && e->document()->filePath() == path)
                return e;
        return nullptr;
    }
    QString notification() const
    {
        const NotificationBar *bar = window.findChild<NotificationBar *>();
        const QLabel *label = bar ? bar->findChild<QLabel *>() : nullptr;
        return bar && bar->isVisible() && label ? label->text() : QString();
    }
};

const QByteArray kA = "int foo = 1;\n/*\xF0\x9F\x98\x80*/ int bar = foo;\n";
const QByteArray kB = "int use() { return foo; }\n";

} // namespace

void TestC3Lsp::renameAppliesWorkspaceEdit_data()
{
    QTest::addColumn<QString>("form");
    QTest::newRow("documentChanges") << QStringLiteral("documentChanges");
    QTest::newRow("changes") << QStringLiteral("changes");
}

// Bug 2: renameResult was emitted and nothing heard it. The edit now applies:
// one undo step per document, UTF-16 columns (the emoji is two units), and a
// file that was not open opens in a tab, modified and not written.
void TestC3Lsp::renameAppliesWorkspaceEdit()
{
    QFETCH(QString, form);
    Project p;
    const QString a = p.write(QStringLiteral("a.cpp"), kA), b = p.write(QStringLiteral("b.cpp"), kB);
    const QJsonArray editsA{textEdit(0, 4, 7, QStringLiteral("baz")), textEdit(1, 17, 20, QStringLiteral("baz"))};
    const QJsonArray editsB{textEdit(0, 19, 22, QStringLiteral("baz"))};
    QJsonObject workspaceEdit;
    if (form == QLatin1String("changes"))
        workspaceEdit[QStringLiteral("changes")] = QJsonObject{{uriOf(a), editsA}, {uriOf(b), editsB}};
    else
        workspaceEdit[QStringLiteral("documentChanges")] = QJsonArray{
            documentEdit(uriOf(a), QJsonValue::Null, editsA), documentEdit(uriOf(b), QJsonValue::Null, editsB)};
    const QString editFile = p.dir.filePath(QStringLiteral("edit.json"));
    QVERIFY(regression::writeBytes(editFile, QJsonDocument(workspaceEdit).toJson()));
    QVERIFY(p.configure(QStringLiteral("rename=") + editFile));
    p.window.show();
    Editor *ea = p.open(a);
    QVERIFY(ea && p.client());
    p.client()->rename(uriOf(a), 0, 5, QStringLiteral("baz"));
    QTRY_COMPARE_WITH_TIMEOUT(ea->rawText(), QStringLiteral("int baz = 1;\n/*😀*/ int bar = baz;\n"), 5000);
    Editor *eb = p.editorFor(b);
    QVERIFY2(eb, "the file that was not open was not opened in a tab");
    QCOMPARE(eb->rawText(), QStringLiteral("int use() { return baz; }\n"));
    QVERIFY(eb->document()->isModified());
    QCOMPARE(regression::readBytes(b), kB);  // not written behind the user's back
    QCOMPARE(regression::readBytes(a), kA);
    ea->undo();
    QCOMPARE(ea->rawText(), QString::fromUtf8(kA));
}

// A read-only document is refused, with a message, and left as it was.
void TestC3Lsp::renameRefusesReadOnlyDocument()
{
    Project p;
    const QString a = p.write(QStringLiteral("a.cpp"), kA);
    const QJsonObject workspaceEdit{{"changes", QJsonObject{{uriOf(a), QJsonArray{textEdit(0, 4, 7, "baz")}}}}};
    const QString editFile = p.dir.filePath(QStringLiteral("edit.json"));
    QVERIFY(regression::writeBytes(editFile, QJsonDocument(workspaceEdit).toJson()));
    QVERIFY(p.configure(QStringLiteral("rename=") + editFile));
    p.window.show();
    Editor *ea = p.open(a);
    QVERIFY(ea && p.client());
    ea->document()->setReadOnly(true);
    QSignalSpy renamed(p.client(), &LSPClient::renameResult);
    p.client()->rename(uriOf(a), 0, 5, QStringLiteral("baz"));
    QVERIFY(renamed.wait(5000));
    QTRY_VERIFY_WITH_TIMEOUT(p.notification().contains(QStringLiteral("read-only")), 3000);
    QCOMPARE(ea->rawText(), QString::fromUtf8(kA));
    QVERIFY(!ea->document()->isModified());
}

void TestC3Lsp::renameRefusesUnsafeEdits_data()
{
    QTest::addColumn<QString>("kind");
    QTest::addColumn<QString>("reason");
    QTest::newRow("stale version") << QStringLiteral("stale") << QStringLiteral("changed after");
    QTest::newRow("file operation") << QStringLiteral("create") << QStringLiteral("create a file");
    QTest::newRow("overlapping edits") << QStringLiteral("overlap") << QStringLiteral("overlapping");
}

// Nothing is applied when the edit was computed against another version,
// creates, renames or deletes a file, or has overlapping ranges.
void TestC3Lsp::renameRefusesUnsafeEdits()
{
    QFETCH(QString, kind);
    QFETCH(QString, reason);
    Project p;
    const QString a = p.write(QStringLiteral("a.cpp"), kA);
    QJsonArray edits{textEdit(0, 4, 7, QStringLiteral("baz"))};
    if (kind == QLatin1String("overlap"))
        edits.append(textEdit(0, 5, 9, QStringLiteral("q")));
    QJsonArray changes{documentEdit(uriOf(a), kind == QLatin1String("stale") ? 999 : 1, edits)};
    if (kind == QLatin1String("create"))
        changes.append(QJsonObject{{"kind", "create"}, {"uri", uriOf(p.root + QStringLiteral("/new.cpp"))}});
    const QString editFile = p.dir.filePath(QStringLiteral("edit.json"));
    QVERIFY(regression::writeBytes(editFile, QJsonDocument(QJsonObject{{"documentChanges", changes}}).toJson()));
    QVERIFY(p.configure(QStringLiteral("rename=") + editFile));
    p.window.show();
    Editor *ea = p.open(a);
    QVERIFY(ea && p.client());
    QSignalSpy renamed(p.client(), &LSPClient::renameResult);
    p.client()->rename(uriOf(a), 0, 5, QStringLiteral("baz"));
    QVERIFY(renamed.wait(5000));
    QTRY_VERIFY_WITH_TIMEOUT(p.notification().contains(reason), 3000);
    QVERIFY(p.notification().contains(QStringLiteral("not applied")));
    QCOMPARE(ea->rawText(), QString::fromUtf8(kA));
    QVERIFY(!ea->document()->isModified());
}

void TestC3Lsp::didSaveAndDidCloseAreSent_data()
{
    QTest::addColumn<QString>("modes");
    QTest::addColumn<int>("expectedSaves");
    QTest::addColumn<bool>("withText");
    QTest::newRow("includeText") << QStringLiteral("save-text") << 1 << true;
    QTest::newRow("save without text") << QStringLiteral("save-plain") << 1 << false;
    QTest::newRow("no save capability") << QString() << 0 << false;
}

// Bug 3: the bridge's onEditorSaved/onEditorClosed were never called. A save
// sends didSave (with the text when the server asked) after the edits it
// saves; closing the document's last view sends didClose at once.
void TestC3Lsp::didSaveAndDidCloseAreSent()
{
    QFETCH(QString, modes);
    QFETCH(int, expectedSaves);
    QFETCH(bool, withText);
    Project p;
    const QString a = p.write(QStringLiteral("a.cpp"), kA), other = p.write(QStringLiteral("o.cpp"), kB);
    QVERIFY(p.configure(modes.isEmpty() ? QStringLiteral("none") : modes));
    p.window.show();
    QVERIFY(p.open(other));
    Editor *ea = p.open(a);
    QVERIFY(ea);
    ea->insertText(QStringLiteral("// saved\n"));
    p.window.saveFile();
    QCOMPARE(regression::readBytes(a), ea->rawText().toUtf8());
    const Document *doc = ea->document();
    QVERIFY(p.client()->trackerFor(doc));
    p.window.closeFile();  // a, the current tab
    QVERIFY2(!p.client()->trackerFor(doc), "didClose waited for the Document's deferred delete");
    QTRY_COMPARE_WITH_TIMEOUT(c3Logged(p.log, QStringLiteral("textDocument/didClose")).size(), 1, 3000);
    const QList<QJsonObject> saves = c3Logged(p.log, QStringLiteral("textDocument/didSave"));
    QCOMPARE(saves.size(), expectedSaves);
    const QJsonObject close = c3Logged(p.log, QStringLiteral("textDocument/didClose")).value(0);
    QCOMPARE(close["params"]["textDocument"]["uri"].toString(), uriOf(a));
    if (expectedSaves) {
        QCOMPARE(saves[0]["params"]["textDocument"]["uri"].toString(), uriOf(a));
        QCOMPARE(saves[0]["params"].toObject().contains(QStringLiteral("text")), withText);
        if (withText)
            QCOMPARE(saves[0]["params"]["text"].toString(), QString::fromUtf8(regression::readBytes(a)));
        QVERIFY(c3Logged(p.log, QStringLiteral("textDocument/didChange")).size() >= 1);
    }
}

// A save to another path (Save As) closes the old URI and opens the new one,
// then sends didSave for it. The dialog is skipped: the Document is saved and
// the bridge told, as MainWindow::finishEditorSave does.
void TestC3Lsp::saveAsReopensUnderTheNewUri()
{
    using K = LspSaveKind;
    QCOMPARE(LSPClient::parseSaveKind({{"textDocumentSync", 2}}), K::Plain);  // a bare kind, as VS Code
    QCOMPARE(LSPClient::parseSaveKind({{"textDocumentSync", QJsonObject{{"save", true}}}}), K::Plain);
    QCOMPARE(LSPClient::parseSaveKind({{"textDocumentSync", QJsonObject{{"save", false}}}}), K::None);
    QCOMPARE(LSPClient::parseSaveKind({}), K::None);
    Project p;
    const QString a = p.write(QStringLiteral("a.cpp"), kA), moved = p.root + QStringLiteral("/moved.cpp");
    QVERIFY(p.configure(QStringLiteral("save-plain")));
    p.window.show();
    Editor *ea = p.open(a);
    LSPBridge *bridge = p.window.findChild<LSPBridge *>();
    QVERIFY(ea && bridge);
    QCOMPARE(ea->document()->saveAs(moved), SaveResult::Ok);
    bridge->onEditorSaved(ea);
    QTRY_COMPARE_WITH_TIMEOUT(c3Logged(p.log, QStringLiteral("textDocument/didSave")).size(), 1, 3000);
    const QJsonObject close = c3Logged(p.log, QStringLiteral("textDocument/didClose")).value(0);
    QCOMPARE(close["params"]["textDocument"]["uri"].toString(), uriOf(a));
    QCOMPARE(p.opened(moved), 1);
    const QJsonObject save = c3Logged(p.log, QStringLiteral("textDocument/didSave")).value(0);
    QCOMPARE(save["params"]["textDocument"]["uri"].toString(), uriOf(moved));
}

// Bug 5: URIs were "file://" + path, so a space, '#' or '%' in a path made an
// invalid URI. They are percent-encoded now, and a server's URI is decoded:
// its diagnostics reach the editor and its definition opens the right file.
void TestC3Lsp::fileUrisArePercentEncoded()
{
    Project p(QStringLiteral("my project #1 %41"));
    const QString a = p.write(QStringLiteral("a b.cpp"), kA);
    QVERIFY(p.configure(QStringLiteral("diagnose")));
    p.window.show();
    Editor *ea = p.open(a);
    QVERIFY2(ea, qPrintable(QStringLiteral("no didOpen for %1 in:\n%2")
                                .arg(uriOf(a), QString::fromUtf8(regression::readBytes(p.log)))));
    const QJsonObject init = c3Logged(p.log, QStringLiteral("initialize")).value(0);
    QCOMPARE(init["params"]["rootUri"].toString(), uriOf(p.root));
    QTRY_VERIFY_WITH_TIMEOUT(ea->send(SCI_INDICATORALLONFOR, 1) & (1 << EditorIds::IND_DIAG_ERROR), 3000);
    ea->setCursorPosition(0);
    QVERIFY(QMetaObject::invokeMethod(&p.window, "gotoDefinition"));
    QTRY_COMPARE_WITH_TIMEOUT(p.window.currentEditor()->currentLine(), 2, 3000);
    QCOMPARE(p.window.currentEditor(), ea);
    for (const QString &path : {a, QStringLiteral("/tmp/café م/x%y#z?.cpp")})
        QCOMPARE(LSPClient::pathFromUri(LSPClient::uriFromPath(path)), path);
    QCOMPARE(LSPClient::pathFromUri(QStringLiteral("file:///tmp/my%20dir/a%2bb.cpp")),
             QStringLiteral("/tmp/my dir/a+b.cpp"));  // another server's encoding
    QCOMPARE(LSPClient::pathFromUri(QStringLiteral("untitled:Untitled-1")), QString());
}
