// C3 suite, third part: findings of the output gate on PR #45, round 1
// (Umar's probes, promoted to regression tests). Through MainWindow, with the
// fixture in test_c3_lsp_project.h.
#include "test_c3_lsp_project.h"

#include <QSignalSpy>

using namespace c3;

namespace {

const QByteArray kFoo = "int foo = 1;\n";

} // namespace

// F1: a server that follows the spec sends the unversioned changes form (the
// client does not advertise documentChanges), so a version check alone missed
// text typed while the server worked; the edit landed at stale offsets
// ("//baz\nint foo = 1;\n"). The client now records each document's version
// when it sends the request and the whole edit is refused if one changed.
void TestC3Lsp::renameRefusesTextTypedDuringTheRequest()
{
    Project p;
    const QString a = p.write(QStringLiteral("a.cpp"), kFoo);
    QVERIFY(p.configureRename(QJsonObject{{"changes", QJsonObject{{uriOf(a), QJsonArray{textEdit(0, 4, 7, "baz")}}}}},
                              QStringLiteral(",rename-slow")));
    p.window.show();
    Editor *ea = p.open(a);
    QVERIFY(ea && p.client());
    QSignalSpy renamed(p.client(), &LSPClient::renameResult);
    p.client()->rename(uriOf(a), 0, 5, QStringLiteral("baz"));
    ea->setCursorPosition(0);
    ea->insertText(QStringLiteral("//\n"));  // the user types while the server computes
    QVERIFY(renamed.wait(5000));
    QTRY_VERIFY_WITH_TIMEOUT(p.notification().contains(QStringLiteral("not applied")), 3000);
    QCOMPARE(ea->rawText(), QStringLiteral("//\nint foo = 1;\n"));
    QVERIFY(p.notification().contains(QStringLiteral("changed after")));
}

void TestC3Lsp::renameMergesOneFileSpelledTwice_data()
{
    QTest::addColumn<QString>("form");
    QTest::addColumn<QString>("expected");
    QTest::newRow("changes: merged") << QStringLiteral("changes")
                                     << QStringLiteral("int longername = 1;\nint QQQ = foo;\n");
    // documentChanges apply in sequence, so two entries for one document
    // cannot be merged as if both were computed against the same text.
    QTest::newRow("documentChanges: refused") << QStringLiteral("documentChanges")
                                              << QStringLiteral("int foo = 1;\nint bar = foo;\n");
}

// F2: one file under two spellings of its URI became two edit lists, each
// converted against the original text and applied one after the other, which
// corrupted it ("int longername = QQQint bar = foo;\n").
void TestC3Lsp::renameMergesOneFileSpelledTwice()
{
    QFETCH(QString, form);
    QFETCH(QString, expected);
    Project p;
    const QString a = p.write(QStringLiteral("a.cpp"), "int foo = 1;\nint bar = foo;\n");
    const QString alt = uriOf(a).replace(QStringLiteral("a.cpp"), QStringLiteral("%61.cpp"));
    const QJsonArray first{textEdit(0, 4, 7, QStringLiteral("longername"))};
    const QJsonArray second{QJsonObject{{"range", QJsonObject{{"start", QJsonObject{{"line", 1}, {"character", 4}}},
                                                              {"end", QJsonObject{{"line", 1}, {"character", 7}}}}},
                                        {"newText", "QQQ"}}};
    const QJsonObject workspaceEdit = form == QLatin1String("changes")
        // Keys iterate sorted, so "%61.cpp" (the line-0 edit) comes first.
        ? QJsonObject{{"changes", QJsonObject{{alt, first}, {uriOf(a), second}}}}
        : QJsonObject{{"documentChanges", QJsonArray{documentEdit(uriOf(a), QJsonValue::Null, first),
                                                     documentEdit(alt, QJsonValue::Null, second)}}};
    QVERIFY(p.configureRename(workspaceEdit));
    p.window.show();
    Editor *ea = p.open(a);
    QVERIFY(ea && p.client());
    p.client()->rename(uriOf(a), 0, 5, QStringLiteral("x"));
    QTRY_VERIFY_WITH_TIMEOUT(p.notification().contains(QStringLiteral("Rename Symbol")), 5000);
    QCOMPARE(ea->rawText(), expected);
}

// F3: the version and unsent-edit checks looked the document up by the
// server's spelling of its URI. QUrl leaves '(' and ')' as they are and
// servers escape them, so "%28" slipped past the check.
void TestC3Lsp::staleCheckMatchesAnotherEncodingOfThePath()
{
    Project p;
    const QString a = p.write(QStringLiteral("x(1).cpp"), kFoo);
    QString serverUri = uriOf(a);
    serverUri.replace(QLatin1Char('('), QStringLiteral("%28")).replace(QLatin1Char(')'), QStringLiteral("%29"));
    QVERIFY(serverUri != uriOf(a));
    QVERIFY(p.configureRename(
        QJsonObject{{"documentChanges", QJsonArray{documentEdit(serverUri, 999, QJsonArray{textEdit(0, 4, 7, "baz")})}}}));
    p.window.show();
    Editor *ea = p.open(a);
    QVERIFY(ea && p.client());
    p.client()->rename(uriOf(a), 0, 5, QStringLiteral("baz"));
    QTRY_VERIFY_WITH_TIMEOUT(p.notification().contains(QStringLiteral("Rename Symbol")), 5000);
    QCOMPARE(ea->rawText(), QString::fromUtf8(kFoo));  // version 999 is stale
    QVERIFY(p.notification().contains(QStringLiteral("changed after")));
}

// F4: an error reply ("Cannot rename here") was reported as "no changes".
void TestC3Lsp::renameErrorIsShown()
{
    Project p;
    const QString a = p.write(QStringLiteral("a.cpp"), kFoo);
    QVERIFY(p.configure(QStringLiteral("rename-error")));
    p.window.show();
    Editor *ea = p.open(a);
    QVERIFY(ea && p.client());
    p.client()->rename(uriOf(a), 0, 5, QStringLiteral("x"));
    QTRY_VERIFY_WITH_TIMEOUT(p.notification().contains(QStringLiteral("Cannot rename here")), 5000);
    QVERIFY(!p.notification().contains(QStringLiteral("no changes")));
}

// F5: a refused rename had already opened tabs for the files it named that
// were not open. Every check now runs before any file is opened.
void TestC3Lsp::refusedRenameOpensNoTab()
{
    Project p;
    const QString a = p.write(QStringLiteral("a.cpp"), kFoo), b = p.write(QStringLiteral("b.cpp"), kFoo);
    const QString c = p.write(QStringLiteral("c.cpp"), kFoo);
    const QJsonArray edit{textEdit(0, 4, 7, QStringLiteral("baz"))};
    QVERIFY(p.configureRename(QJsonObject{{"documentChanges", QJsonArray{
        documentEdit(uriOf(a), QJsonValue::Null, edit), documentEdit(uriOf(c), QJsonValue::Null, edit),
        documentEdit(uriOf(b), QJsonValue::Null, edit)}}}));
    p.window.show();
    Editor *ea = p.open(a);
    Editor *eb = p.open(b);
    QVERIFY(ea && eb && p.client());
    eb->document()->setReadOnly(true);
    p.client()->rename(uriOf(a), 0, 5, QStringLiteral("baz"));
    QTRY_VERIFY_WITH_TIMEOUT(p.notification().contains(QStringLiteral("not applied")), 5000);
    QVERIFY(p.notification().contains(QStringLiteral("read-only")));
    QVERIFY2(!p.editorFor(c), "a refused rename opened c.cpp in a tab");
    QCOMPARE(ea->rawText(), QString::fromUtf8(kFoo));
}

// F7: a server started again after its predecessor exited never heard of the
// documents already open, so they had no language features until reopened.
void TestC3Lsp::restartedServerGetsTheOpenDocuments()
{
    Project p;
    const QString a = p.write(QStringLiteral("a.cpp"), kFoo), b = p.write(QStringLiteral("b.cpp"), kFoo);
    QVERIFY(p.configure(QStringLiteral("exit-after-init")));
    p.window.show();
    QVERIFY(p.window.openFile(a));
    QVERIFY(p.client());
    QTRY_VERIFY_WITH_TIMEOUT(!p.client()->isRunning(), 5000);  // the first server is gone
    const QString log2 = p.dir.filePath(QStringLiteral("second.log"));
    QVERIFY(c3ConfigureCppServer(log2, QStringLiteral("none")));
    QVERIFY(p.window.openFile(b));
    auto openedOn2 = [&](const QString &path) {
        int count = 0;
        for (const QJsonObject &m : c3Logged(log2, QStringLiteral("textDocument/didOpen")))
            count += m["params"]["textDocument"]["uri"].toString() == uriOf(path);
        return count;
    };
    QTRY_COMPARE_WITH_TIMEOUT(openedOn2(b), 1, 5000);
    QTRY_COMPARE_WITH_TIMEOUT(openedOn2(a), 1, 3000);
    QTest::qWait(200);
    QCOMPARE(openedOn2(a), 1);
    QCOMPARE(openedOn2(b), 1);
}
