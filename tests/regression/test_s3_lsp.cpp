// S3 suite: LSP incremental sync (spec 2026-11-28-scintilla-migration 3.8.1,
// 5.5). The server is this binary run with --fake-lsp (test_s3_lsp_server.cpp):
// it logs every message, keeps a UTF-16 shadow of each document by applying the
// changes it receives, answers hover with that shadow and definition from it.
#include "support.h"
#include "editor_driver.h"
#include "test_s3_lsp.h"

#include "core/document.h"
#include "core/lspchangetracker.h"
#include "core/lspclient.h"
#include "core/lspmanager.h"
#include "core/textbuffer.h"
#include "ui/editor.h"
#include "ui/mainwindow.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QStandardPaths>

#include <cstdio>
#include <functional>
#include <memory>

namespace {

QString uriOf(const QString &path)
{
    return QStringLiteral("file://") + path;
}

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

QStringList loggedMethods(const QString &logPath)
{
    QStringList methods;
    const QList<QByteArray> lines = regression::readBytes(logPath).split('\n');
    for (const QByteArray &line : lines)
        if (!line.isEmpty())
            methods << QJsonDocument::fromJson(line).object()[QStringLiteral("method")].toString();
    return methods;
}

// One fake server and a client for it.
struct Harness {
    regression::TempDir dir;
    QString log = dir.filePath(QStringLiteral("server.log"));
    std::unique_ptr<LSPClient> client;

    bool start(const QString &sync)
    {
        client = std::make_unique<LSPClient>(QCoreApplication::applicationFilePath(),
                                             QStringList{"--fake-lsp", log, sync});
        QSignalSpy ready(client.get(), &LSPClient::initialized);
        client->initialize(dir.path());
        return ready.count() > 0 || ready.wait(5000);
    }
    // Hover answers with the server's shadow. As a request it also flushes
    // first and, being answered, proves every earlier message was handled.
    QString serverText(const QString &uri)
    {
        QSignalSpy hover(client.get(), &LSPClient::hoverResult);
        client->hover(uri, 0, 0);
        return hover.wait(5000) ? hover.first().first().toString() : QStringLiteral("<no hover reply>");
    }
    QString writeFile(const QString &name, const QByteArray &bytes)
    {
        const QString path = dir.filePath(name);
        return regression::writeBytes(path, bytes) ? path : QString();
    }
};

QString describe(const LspContentChange &c)
{
    if (c.full)
        return QStringLiteral("full '%1'").arg(c.text);
    return QStringLiteral("%1:%2-%3:%4 '%5'").arg(c.startLine).arg(c.startChar).arg(c.endLine).arg(c.endChar).arg(c.text);
}

struct ThresholdGuard {
    ~ThresholdGuard()
    {
        Document::setSizeThresholdsForTest(Document::MEDIUM_FILE_THRESHOLD, Document::LARGE_FILE_THRESHOLD);
    }
};

// Records Qt's refused-connection warnings while alive. From Qt 6.3 a lambda
// connected with Qt::UniqueConnection is refused with this warning and never
// runs. Qt 6.2 neither warns nor refuses, so on 6.2 this records nothing: only
// a run on Qt >= 6.3 (CI) can catch a refused-connection regression.
struct ConnectWarnings {
    static QStringList &seen()
    {
        static QStringList messages;
        return messages;
    }
    static void record(QtMsgType type, const QMessageLogContext &context, const QString &message)
    {
        if (context.category && qstrcmp(context.category, "qt.core.qobject.connect") == 0)
            seen() << message;
        if (previous())
            previous()(type, context, message);
    }
    static QtMessageHandler &previous()
    {
        static QtMessageHandler handler = nullptr;
        return handler;
    }
    ConnectWarnings()
    {
        seen().clear();
        previous() = qInstallMessageHandler(record);
    }
    ~ConnectWarnings() { qInstallMessageHandler(previous()); }
};

// The S3 replay: 30 edits through the editor, the document and a reload.
QList<std::function<void()>> replayEdits(Editor *e, Document *d, const QString &path)
{
    auto at = [d](const char *s) { return int(d->text().indexOf(QString::fromUtf8(s))); };
    auto altShiftDown = [e] { keyChord(e, Qt::Key_Down, Qt::AltModifier | Qt::ShiftModifier); };
    return {
        [=] { typeText(e, QStringLiteral("x")); },
        [=] { e->insertText(QStringLiteral("😀")); },
        [=] { e->insertText(QStringLiteral("// تعليق عربي\n")); },
        [=] { keyChord(e, Qt::Key_Backspace); },
        [=] { keyChord(e, Qt::Key_Backspace); },
        [=] { undo(e); },
        [=] { undo(e); },
        [=] { redo(e); },
        [=] { e->replaceRange(0, 3, QStringLiteral("REPL"), false); },
        [=] { keyChord(e, Qt::Key_Return); },
        [=] { selectRange(e, at("foo"), at("foo") + 3); keyChord(e, Qt::Key_L, Qt::ControlModifier | Qt::ShiftModifier);
              typeText(e, QStringLiteral("bar")); },
        [=] { typeText(e, QStringLiteral("Z")); },
        [=] { keyChord(e, Qt::Key_Backspace); },
        [=] { keyChord(e, Qt::Key_Escape); moveTo(e, at("bar")); altShiftDown(); altShiftDown();
              typeText(e, QStringLiteral("-")); },
        [=] { keyChord(e, Qt::Key_Escape); moveTo(e, at("-bar")); altShiftDown(); altShiftDown();
              keyChord(e, Qt::Key_Right, Qt::AltModifier | Qt::ShiftModifier); keyChord(e, Qt::Key_Delete); },
        [=] { undo(e); },
        [=] { redo(e); },
        [=] { d->setText(QStringLiteral("int alpha = 1;\nint beta = 2;\n// نهاية 🎉\n")); },
        [=] { undo(e); },
        [=] { redo(e); },
        [=] { moveTo(e, int(d->text().size())); e->insertText(QStringLiteral("a\r\nb\rc")); },
        [=] { moveTo(e, 0); e->insertText(QStringLiteral("🎉🎉")); },
        [=] { selectRange(e, at("alpha"), at("beta")); typeText(e, QStringLiteral("q")); },
        [=] { keyChord(e, Qt::Key_Delete); },
        [=] { e->replaceRange(at("b\rc"), at("b\rc") + 3, QStringLiteral("ب😀"), false); },
        [=] { typeText(e, QStringLiteral("ok")); },
        [=] { undo(e); },
        [=] { undo(e); },
        [=] { regression::writeBytes(path, "int reloaded = 0;\nint other = reloaded;\n"); d->load(path); },
        [=] { moveTo(e, 4); typeText(e, QStringLiteral("X")); },
    };
}

QHash<QString, int> didChangesPerUri(const QString &log)
{
    QHash<QString, int> counts;
    for (const QJsonObject &m : loggedMessages(log, QStringLiteral("textDocument/didChange")))
        ++counts[m["params"]["textDocument"]["uri"].toString()];
    return counts;
}

bool allRanged(const QString &log, const QString &uri)
{
    for (const QJsonObject &m : loggedMessages(log, QStringLiteral("textDocument/didChange"))) {
        if (m["params"]["textDocument"]["uri"].toString() != uri)
            continue;
        for (const QJsonValue &c : m["params"]["contentChanges"].toArray())
            if (!c.toObject().contains(QStringLiteral("range")))
                return false;
    }
    return true;
}

// Points LSPManager's user config (in the suite's scratch profile) at the
// fake, one server process for C++ and another for Python.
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

// The manual receipt's sequence (DoD 3), driven against the fake: ten edits
// with Arabic in a comment and emoji, then the caret on the call site.
// Returns the 1-based line of the definition in the edited text.
int tenEditsThenCallSite(Editor *eb, Document *doc)
{
    auto at = [doc](const char *s) { return int(doc->text().indexOf(QString::fromUtf8(s))); };
    moveTo(eb, 0);
    eb->insertText(QStringLiteral("// تعليق بالعربية\n"));
    eb->insertText(QStringLiteral("// 😀 emoji\n"));
    typeText(eb, QStringLiteral("int pad;"));
    keyChord(eb, Qt::Key_Return);
    moveTo(eb, at("return target_fn"));
    eb->insertText(QStringLiteral("/*😀🎉*/ "));
    keyChord(eb, Qt::Key_Backspace);
    undo(eb);
    redo(eb);
    // After the emoji on the same line, so byte columns would land it inside
    // the identifier on the server.
    moveTo(eb, at("target_fn();"));
    eb->insertText(QStringLiteral("::"));
    moveTo(eb, at("target_fn();") + 12);
    eb->insertText(QStringLiteral(" // نداء 🎉"));
    moveTo(eb, at("target_fn();") + 3);
    return int(doc->text().left(at("int target_fn")).count(QLatin1Char('\n'))) + 1;
}

int visiblePopups(Editor *editor)
{
    int visible = 0;
    for (CompletionPopup *popup : editor->findChildren<CompletionPopup *>())
        visible += popup->isVisible() ? 1 : 0;
    return visible;
}

// QToolTip parents its label to the widget the tip was shown for.
QWidget *tooltipOwner()
{
    for (QWidget *w : QApplication::topLevelWidgets())
        if (w->inherits("QTipLabel") && w->isVisible())
            return w->parentWidget();
    return nullptr;
}

} // namespace

class TestS3Lsp : public QObject
{
    Q_OBJECT

private slots:
    void trackerRecordsUtf16Ranges();
    void shadowReplayThirtyEdits();
    void didChangeParamsShape();
    void syncKindParsing();
    void fullAndNoneSync();
    void flushBeforeCompletionRequest();
    void largeFileGetsNoTracker();
    void bridgeFlushesEveryDocumentAndGoesToDefinition();
    void hoverAndCompletionShowOnlyInCurrentEditor();
};

// Byte positions in, (line, UTF-16 character) out; deletes read at BeforeDelete.
void TestS3Lsp::trackerRecordsUtf16Ranges()
{
    Document doc;
    doc.setText(QStringLiteral("aé😀b\nx"));
    TextBuffer *buffer = doc.buffer();
    LspChangeTracker tracker(buffer);
    QVERIFY(!tracker.hasPending());
    buffer->insertUtf8(7, "Z");  // a(1) é(2) 😀(4) | b
    buffer->deleteRange(3, 4);   // the emoji
    buffer->deleteRange(4, 2);   // "b\n"
    buffer->insertUtf8(0, QStringLiteral("سلام").toUtf8());
    QVERIFY(tracker.hasPending());
    QStringList got;
    for (const LspContentChange &c : tracker.takePending())
        got << describe(c);
    QCOMPARE(got, QStringList({"0:4-0:4 'Z'", "0:2-0:4 ''", "0:3-1:0 ''", QStringLiteral("0:0-0:0 'سلام'")}));
    QVERIFY(!tracker.hasPending());
}

void TestS3Lsp::shadowReplayThirtyEdits()
{
    Harness h;
    QVERIFY(h.start(QStringLiteral("{\"openClose\":true,\"change\":2}")));
    const QString path = h.writeFile(QStringLiteral("replay.cpp"), "foo one\nfoo two\nfoo three\n");
    Document doc;
    QVERIFY(doc.load(path));
    Editor editor(&doc);
    editor.resize(800, 600);
    editor.show();
    const QString uri = uriOf(path);
    QVERIFY(h.client->openDocument(&doc, uri, QStringLiteral("cpp")));
    QCOMPARE(h.serverText(uri), doc.text());
    const QList<std::function<void()>> edits = replayEdits(&editor, &doc, path);
    QCOMPARE(edits.size(), 30);
    for (int i = 0; i < edits.size(); ++i) {
        edits[i]();
        const QString server = h.serverText(uri);
        QVERIFY2(server == doc.text(), qPrintable(QStringLiteral("edit %1: server [%2] buffer [%3]")
                                                       .arg(i + 1).arg(server, doc.text())));
    }
    const QList<QJsonObject> opens = loggedMessages(h.log, QStringLiteral("textDocument/didOpen"));
    QCOMPARE(opens.size(), 1);
    QCOMPARE(opens[0]["params"]["textDocument"]["version"].toInt(), 1);
    const QList<QJsonObject> changes = loggedMessages(h.log, QStringLiteral("textDocument/didChange"));
    QCOMPARE(changes.size(), 30);
    QList<int> fullAt;
    for (int i = 0; i < changes.size(); ++i) {
        QCOMPARE(changes[i]["params"]["textDocument"]["version"].toInt(), i + 2);
        for (const QJsonValue &c : changes[i]["params"]["contentChanges"].toArray())
            if (!c.toObject().contains(QStringLiteral("range")))
                fullAt << i + 1;
    }
    QCOMPARE(fullAt, QList<int>({29}));  // only the reload sends the whole text
}

void TestS3Lsp::didChangeParamsShape()
{
    QVector<LspContentChange> changes(2);
    changes[0] = LspContentChange{false, 1, 2, 3, 4, QStringLiteral("x😀")};
    changes[1].full = true;
    changes[1].text = QStringLiteral("whole");
    const QJsonObject p = LSPClient::didChangeParams(QStringLiteral("file:///t.cpp"), 7, changes);
    QCOMPARE(p["textDocument"].toObject(), QJsonObject({{"uri", "file:///t.cpp"}, {"version", 7}}));
    const QJsonArray cc = p["contentChanges"].toArray();
    QCOMPARE(cc.size(), 2);
    const QJsonObject range{{"start", QJsonObject{{"line", 1}, {"character", 2}}},
                            {"end", QJsonObject{{"line", 3}, {"character", 4}}}};
    QCOMPARE(cc[0].toObject(), QJsonObject({{"range", range}, {"text", QStringLiteral("x😀")}}));
    QCOMPARE(cc[1].toObject(), QJsonObject({{"text", "whole"}}));
}

void TestS3Lsp::syncKindParsing()
{
    using K = LspSyncKind;
    QCOMPARE(LSPClient::parseSyncKind({{"textDocumentSync", 2}}), K::Incremental);
    QCOMPARE(LSPClient::parseSyncKind({{"textDocumentSync", 1}}), K::Full);
    QCOMPARE(LSPClient::parseSyncKind({{"textDocumentSync", 0}}), K::None);
    QCOMPARE(LSPClient::parseSyncKind({{"textDocumentSync", QJsonObject{{"openClose", true}, {"change", 2}}}}),
             K::Incremental);
    QCOMPARE(LSPClient::parseSyncKind({{"textDocumentSync", QJsonObject{{"change", 1}}}}), K::Full);
    QCOMPARE(LSPClient::parseSyncKind({{"textDocumentSync", QJsonObject{{"openClose", true}}}}), K::None);
    QCOMPARE(LSPClient::parseSyncKind({}), K::None);
    Harness h;
    QVERIFY(h.start(QStringLiteral("{\"openClose\":true,\"change\":2}")));
    QCOMPARE(h.client->syncKind(), K::Incremental);
}

// Full sends the whole text with no range; None (absent) sends no didChange.
void TestS3Lsp::fullAndNoneSync()
{
    for (const QString &sync : {QStringLiteral("1"), QStringLiteral("absent")}) {
        Harness h;
        QVERIFY(h.start(sync));
        const QString path = h.writeFile(QStringLiteral("s.cpp"), "int a;\n");
        Document doc;
        QVERIFY(doc.load(path));
        QVERIFY(h.client->openDocument(&doc, uriOf(path), QStringLiteral("cpp")));
        doc.buffer()->insertUtf8(0, "x");
        h.client->flushChanges();
        h.serverText(uriOf(path));
        const QList<QJsonObject> changes = loggedMessages(h.log, QStringLiteral("textDocument/didChange"));
        if (sync == QLatin1String("absent")) {
            QCOMPARE(h.client->syncKind(), LspSyncKind::None);
            QCOMPARE(changes.size(), 0);
            continue;
        }
        QCOMPARE(h.client->syncKind(), LspSyncKind::Full);
        QCOMPARE(changes.size(), 1);
        QCOMPARE(changes[0]["params"]["contentChanges"].toArray(), QJsonArray({QJsonObject{{"text", doc.text()}}}));
    }
}

void TestS3Lsp::flushBeforeCompletionRequest()
{
    Harness h;
    QVERIFY(h.start(QStringLiteral("2")));
    const QString path = h.writeFile(QStringLiteral("c.cpp"), "int a;\n");
    Document doc;
    QVERIFY(doc.load(path));
    QVERIFY(h.client->openDocument(&doc, uriOf(path), QStringLiteral("cpp")));
    doc.buffer()->insertUtf8(0, "x");
    h.client->completion(uriOf(path), 0, 1);
    QCOMPARE(h.serverText(uriOf(path)), doc.text());
    const QStringList methods = loggedMethods(h.log);
    const int change = int(methods.indexOf(QStringLiteral("textDocument/didChange")));
    QVERIFY(change >= 0);
    QVERIFY2(change < methods.indexOf(QStringLiteral("textDocument/completion")), qPrintable(methods.join(' ')));
}

void TestS3Lsp::largeFileGetsNoTracker()
{
    ThresholdGuard guard;
    Document::setSizeThresholdsForTest(64, 128);
    Harness h;
    QVERIFY(h.start(QStringLiteral("2")));
    const QString big = h.writeFile(QStringLiteral("big.cpp"), QByteArray("int a;\n").repeated(40));
    Document doc;
    QVERIFY(doc.load(big));
    QVERIFY(doc.isPartialView());
    QVERIFY(!h.client->openDocument(&doc, uriOf(big), QStringLiteral("cpp")));
    QVERIFY(!h.client->trackerFor(&doc));
    const QString small = h.writeFile(QStringLiteral("small.cpp"), "int a;\n");
    Document editable;
    QVERIFY(editable.load(small));
    QVERIFY(h.client->openDocument(&editable, uriOf(small), QStringLiteral("cpp")));
    QVERIFY(h.client->trackerFor(&editable));
    h.serverText(uriOf(small));
    const QList<QJsonObject> opens = loggedMessages(h.log, QStringLiteral("textDocument/didOpen"));
    QCOMPARE(opens.size(), 1);
    QCOMPARE(opens[0]["params"]["textDocument"]["uri"].toString(), uriOf(small));
}

// Through MainWindow: the debounce flushes a background document of another
// language (another client) too, a LargeFile document is never opened, and a
// definition request right after ten edits lands on the right line because
// the request flushes first.
void TestS3Lsp::bridgeFlushesEveryDocumentAndGoesToDefinition()
{
    ThresholdGuard guard;
    Document::setSizeThresholdsForTest(1024, 2048);
    regression::TempDir dir;
    const QString log = dir.filePath(QStringLiteral("cpp.log"));
    const QString pyLog = dir.filePath(QStringLiteral("python.log"));
    QVERIFY(configureFakeServers(log, pyLog));
    const QString a = dir.filePath(QStringLiteral("a.py")), b = dir.filePath(QStringLiteral("b.cpp"));
    const QString big = dir.filePath(QStringLiteral("big.cpp"));
    QVERIFY(regression::writeBytes(a, "a_value = 1\n"));
    QVERIFY(regression::writeBytes(b, "int target_fn() { return 1; }\nint main() {\n    return target_fn();\n}\n"));
    QVERIFY(regression::writeBytes(big, QByteArray("int a;\n").repeated(400)));
    ConnectWarnings refused;
    MainWindow window;
    window.show();
    Editor *ea = window.openFile(a);
    Editor *eLarge = window.openFile(big);
    Editor *eb = window.openFile(b);
    QVERIFY(ea && eb && eLarge && eLarge->document()->isPartialView());
    QTRY_COMPARE_WITH_TIMEOUT(loggedMessages(log, QStringLiteral("textDocument/didOpen")).size(), 1, 5000);
    QTRY_COMPARE_WITH_TIMEOUT(loggedMessages(pyLog, QStringLiteral("textDocument/didOpen")).size(), 1, 5000);
    QVERIFY2(ConnectWarnings::seen().isEmpty(), qPrintable(ConnectWarnings::seen().join('\n')));
    ea->insertText(QStringLiteral("# a\n"));
    eb->insertText(QStringLiteral("// b\n"));
    QTRY_COMPARE_WITH_TIMEOUT(didChangesPerUri(log).value(uriOf(b)), 1, 3000);
    QTRY_COMPARE_WITH_TIMEOUT(didChangesPerUri(pyLog).value(uriOf(a)), 1, 3000);
    const int expectedLine = tenEditsThenCallSite(eb, eb->document());
    QVERIFY(QMetaObject::invokeMethod(&window, "gotoDefinition"));  // the Go to Definition action
    QTRY_COMPARE_WITH_TIMEOUT(window.currentEditor()->currentLine(), expectedLine, 3000);
    QCOMPARE(window.currentEditor(), eb);
    QVERIFY(allRanged(log, uriOf(b)));
    QCOMPARE(didChangesPerUri(log).value(uriOf(big)), 0);
    for (const QJsonObject &m : loggedMessages(log, QStringLiteral("textDocument/didOpen")))
        QVERIFY(m["params"]["textDocument"]["uri"].toString() != uriOf(big));
    LSPManager::instance().stopAllServers();
}

// Hover and completion results carry no URI, so every editor on the client
// hears them; only the current editor, which asked, may show them.
void TestS3Lsp::hoverAndCompletionShowOnlyInCurrentEditor()
{
    regression::TempDir dir;
    const QString log = dir.filePath(QStringLiteral("cpp.log"));
    QVERIFY(configureFakeServers(log, dir.filePath(QStringLiteral("python.log"))));
    const QString bg = dir.filePath(QStringLiteral("bg.cpp")), cur = dir.filePath(QStringLiteral("cur.cpp"));
    QVERIFY(regression::writeBytes(bg, "int bg;\n") && regression::writeBytes(cur, "int cur;\n"));
    MainWindow window;
    window.show();
    Editor *eBg = window.openFile(bg);  // left in a background tab
    Editor *eCur = window.openFile(cur);
    QVERIFY(eBg && eCur && window.currentEditor() == eCur);
    QTRY_COMPARE_WITH_TIMEOUT(loggedMessages(log, QStringLiteral("textDocument/didOpen")).size(), 2, 5000);
    LSPClient *client = LSPManager::instance().clientForLanguage(eCur->document()->language());
    QVERIFY(client);
    QSignalSpy completed(client, &LSPClient::completionResult);
    eCur->requestLSPCompletion();
    QVERIFY(completed.wait(5000));
    QCOMPARE(visiblePopups(eCur), 1);
    QCOMPARE(visiblePopups(eBg), 0);
    QSignalSpy hovered(client, &LSPClient::hoverResult);
    eCur->requestHover(0, 0);
    QVERIFY(hovered.wait(5000));
    QCOMPARE(tooltipOwner(), static_cast<QWidget *>(eCur));
    LSPManager::instance().stopAllServers();
}

int main(int argc, char *argv[])
{
    if (argc == 4 && qstrcmp(argv[1], "--fake-lsp") == 0)
        return runFakeServer(QString::fromLocal8Bit(argv[2]), QByteArray(argv[3]));
    QApplication app(argc, argv);
    isolateFromUserData();
    TestS3Lsp tc;
    return QTest::qExec(&tc, argc, argv) == 0 ? 0 : 1;
}

#include "test_s3_lsp.moc"
