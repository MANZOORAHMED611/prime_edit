// D3 suite (test_d3_lsp_remote.h), item 4: the server's workspace/applyEdit
// request. The fake sends it before answering a hover (apply-edit mode).
#include "test_d3_lsp_project.h"

#include <QSignalSpy>

#include <functional>

using namespace d3;

namespace {

const QByteArray kA = "int foo = 1;\n";
const QByteArray kB = "int foo2;\n";

// The client's reply to the fake's applyEdit request, or an empty object.
QJsonObject applyEditReply(const QString &log)
{
    for (const QJsonObject &r : logged(log, QString()))
        if (r[QStringLiteral("id")] == QStringLiteral("apply-1"))
            return r;
    return QJsonObject();
}

// Opens a in a C++ project whose fake answers hover with this applyEdit, and
// asks for a hover; returns the client's reply to the applyEdit.
// afterRequest runs once the hover is sent, before the applyEdit can arrive.
QJsonObject runApplyEdit(Project &p, const QString &a, const QJsonObject &edit,
                         const std::function<void()> &afterRequest = {})
{
    const QString editFile = p.dir.filePath(QStringLiteral("apply.json"));
    const QString cpp = QStringLiteral("c++");
    if (!regression::writeBytes(editFile, QJsonDocument(edit).toJson())
        || !configureServers(p.dir.path(), {{cpp, QStringLiteral("apply-edit=") + editFile}}))
        return QJsonObject();
    p.window->show();
    if (!p.window->openFile(a)
        || !QTest::qWaitFor([&] { return p.count(cpp, QStringLiteral("textDocument/didOpen"), a) > 0; }, 5000))
        return QJsonObject();
    p.client(cpp)->hover(uriOf(a), 0, 0);
    if (afterRequest)
        afterRequest();
    (void)QTest::qWaitFor([&] { return !applyEditReply(p.log(cpp)).isEmpty(); }, 5000);
    return applyEditReply(p.log(cpp));
}

}  // namespace

// Item 4: workspace/applyEdit was answered MethodNotFound. It now applies like
// a rename: an open document in one undo step, a file that was not open in a
// new tab, modified and not written; the reply says applied: true. The
// initialize request advertises the capability, as servers require.
void TestD3LspRemote::serverApplyEditIsApplied()
{
    Project p;
    p.write(QStringLiteral("compile_flags.txt"), "");
    const QString a = p.write(QStringLiteral("a.cpp"), kA), b = p.write(QStringLiteral("b.cpp"), kB);
    const QJsonObject edit{{"changes", QJsonObject{{uriOf(a), QJsonArray{textEdit(0, 4, 7, "bar")}},
                                                   {uriOf(b), QJsonArray{textEdit(0, 4, 8, "bar2")}}}}};
    const QJsonObject reply = runApplyEdit(p, a, edit);
    QVERIFY2(!reply.isEmpty(), "the client never answered workspace/applyEdit");
    QVERIFY2(reply.contains(QStringLiteral("result")), QJsonDocument(reply).toJson().constData());
    QCOMPARE(reply["result"]["applied"].toBool(), true);
    QCOMPARE(p.editorFor(a)->rawText(), QStringLiteral("int bar = 1;\n"));
    QVERIFY(p.editorFor(b));
    QCOMPARE(p.editorFor(b)->rawText(), QStringLiteral("int bar2;\n"));
    QVERIFY(p.editorFor(b)->document()->isModified());
    QCOMPARE(regression::readBytes(b), kB);  // nothing written behind the user's back
    const QJsonObject init = logged(p.log(QStringLiteral("c++")), QStringLiteral("initialize")).constFirst();
    QCOMPARE(init["params"]["capabilities"]["workspace"]["applyEdit"].toBool(), true);
}

void TestD3LspRemote::serverApplyEditIsRefusedAllOrNothing_data()
{
    QTest::addColumn<QString>("kind");
    QTest::newRow("read-only file") << QStringLiteral("read-only");
    QTest::newRow("stale version") << QStringLiteral("stale");
    QTest::newRow("overlapping edits") << QStringLiteral("overlap");
    QTest::newRow("file operation") << QStringLiteral("create");
    QTest::newRow("typed before it arrived") << QStringLiteral("typed");
}

// Item 4: the rename path's checks hold for applyEdit, and a refusal changes
// nothing anywhere and opens no tab; the reply gives the reason.
void TestD3LspRemote::serverApplyEditIsRefusedAllOrNothing()
{
    QFETCH(QString, kind);
    Project p;
    p.write(QStringLiteral("compile_flags.txt"), "");
    const QString a = p.write(QStringLiteral("a.cpp"), kA), b = p.write(QStringLiteral("b.cpp"), kB);
    const QJsonArray editA{textEdit(0, 4, 7, "bar")};
    QJsonObject edit{{"changes", QJsonObject{{uriOf(a), editA}, {uriOf(b), QJsonArray{textEdit(0, 4, 8, "x")}}}}};
    if (kind == QLatin1String("read-only")) {
        QVERIFY(QFile::setPermissions(b, QFileDevice::ReadOwner));
    } else if (kind == QLatin1String("stale")) {
        const QJsonObject doc{{"textDocument", QJsonObject{{"uri", uriOf(a)}, {"version", 999}}}, {"edits", editA}};
        edit = QJsonObject{{"documentChanges", QJsonArray{doc}}};
    } else if (kind == QLatin1String("overlap")) {
        edit = QJsonObject{{"changes", QJsonObject{{uriOf(a), QJsonArray{textEdit(0, 4, 7, "x"), textEdit(0, 5, 9, "y")}}}}};
    } else if (kind == QLatin1String("create")) {
        const QJsonObject create{{"kind", "create"}, {"uri", uriOf(p.root + QStringLiteral("/new.cpp"))}};
        edit = QJsonObject{{"documentChanges", QJsonArray{QJsonObject{{"textDocument", QJsonObject{{"uri", uriOf(a)}, {"version", QJsonValue::Null}}}, {"edits", editA}}, create}}};
    }
    // Typed after the server computed the edit: not yet sent, so stale.
    QString expectedA = QString::fromUtf8(kA);
    std::function<void()> afterRequest;
    if (kind == QLatin1String("typed")) {
        expectedA.prepend(QStringLiteral("//"));
        afterRequest = [&] {
            p.editorFor(a)->setCursorPosition(0);
            p.editorFor(a)->insertText(QStringLiteral("//"));
        };
    }
    const QJsonObject reply = runApplyEdit(p, a, edit, afterRequest);
    QVERIFY2(reply.contains(QStringLiteral("result")), QJsonDocument(reply).toJson().constData());
    QCOMPARE(reply["result"]["applied"].toBool(), false);
    QVERIFY2(!reply["result"]["failureReason"].toString().isEmpty(), "a refusal must give its reason");
    QCOMPARE(p.editorFor(a)->rawText(), expectedA);
    QVERIFY2(!p.editorFor(b), "a refused edit must open no tab");
    QFile::setPermissions(b, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
}
