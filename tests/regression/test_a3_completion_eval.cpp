// A3 QA findings.
// 1. Accepting a completion replaced the text back to the last '/' anywhere on
//    the line (division, a // comment, a URL), not only a '/' of the path
//    being completed.
// 2. Evaluate Selection: closing the tab freed the result widget (a child of
//    the editor) while MainWindow kept a raw pointer to it, and an accepted
//    result went to whichever editor was current, not the one evaluated.
#include "support.h"

#include "core/document.h"
#include "core/llmevaluator.h"
#include "editor_driver.h"
#include "ui/completionpopup.h"
#include "ui/editor.h"
#include "ui/evalresultwidget.h"
#include "ui/mainwindow.h"
#include "ui/tabwidget.h"

#include <QDir>
#include <QPointer>
#include <QStandardPaths>
#include <QTcpServer>
#include <QtTest>

namespace {

// A shown editor on a fresh, clean document.
struct EditorFixture {
    Document doc;
    Editor *editor = nullptr;
    explicit EditorFixture(const QString &text)
    {
        doc.setText(text);
        doc.setModified(false);
        editor = new Editor(&doc);
        editor->resize(800, 600);
        editor->show();
    }
    ~EditorFixture() { delete editor; }
};

CompletionPopup *popupOf(Editor *editor)
{
    return editor->findChild<CompletionPopup *>();
}

// Types one character at the end of the text so the popup opens, then accepts
// `completion` through the popup's signal, as Enter or a click does.
QString acceptAtEnd(const QString &text, const QString &typed, const QString &completion)
{
    EditorFixture f(text);
    moveTo(f.editor, f.editor->textLength());
    typeText(f.editor, typed);
    if (!QTest::qWaitFor([&]() { return popupOf(f.editor) && popupOf(f.editor)->isVisible(); }, 3000))
        return QStringLiteral("<no completion popup>");
    emit popupOf(f.editor)->completionSelected(completion);
    return f.editor->toPlainText();
}

// A port on 127.0.0.1 that nothing listens on: bound once, then released.
quint16 closedLocalPort()
{
    QTcpServer server;
    if (!server.listen(QHostAddress::LocalHost, 0))
        return 0;
    const quint16 port = server.serverPort();
    server.close();
    return port;
}

QString endpointFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation)
           + QStringLiteral("/eval-endpoint.json");
}

// A shown window with a.txt ("alpha beta") and b.txt ("other text") open and
// the evaluation endpoint on a closed 127.0.0.1 port, so no request reaches a
// model and the refusal arrives later through the event loop.
struct EvalWindow {
    regression::TempDir tmp;
    MainWindow mw;
    QPointer<Editor> a;
    QPointer<Editor> b;
    LLMEvaluator *evaluator = nullptr;

    EvalWindow()
    {
        EvalEndpoint endpoint;
        endpoint.url = QStringLiteral("http://127.0.0.1:%1/api/generate").arg(closedLocalPort());
        LLMEvaluator::saveEndpoint(endpoint);
        // C4: the first send to an endpoint asks; these cases are past that.
        LLMEvaluator::setEndpointConfirmed(endpoint);
        regression::writeBytes(tmp.filePath(QStringLiteral("a.txt")), "alpha beta");
        regression::writeBytes(tmp.filePath(QStringLiteral("b.txt")), "other text");
        a = mw.openFile(tmp.filePath(QStringLiteral("a.txt")));
        b = mw.openFile(tmp.filePath(QStringLiteral("b.txt")));
        evaluator = mw.findChild<LLMEvaluator *>();
        mw.resize(1000, 700);
        mw.show();
    }
    ~EvalWindow() { QFile::remove(endpointFile()); }

    bool ready() const { return a && b && evaluator && LLMEvaluator::loadEndpoint().url.startsWith("http://127.0.0.1:"); }
    int indexOf(Editor *e) const { return mw.tabWidget()->indexOf(e); }

    // Selects [start, end) in the editor and runs Edit > Evaluate Selection.
    bool evaluateIn(Editor *e, int start, int end)
    {
        mw.setCurrentTabIndex(indexOf(e));
        selectRange(e, start, end);
        return QMetaObject::invokeMethod(&mw, "evaluateSelection", Qt::DirectConnection);
    }
};

} // namespace

class TestA3CompletionEval : public QObject
{
    Q_OBJECT

private slots:
    void completionAfterDivisionKeepsLine();
    void completionAfterLineCommentKeepsLine();
    void completionAfterUrlKeepsLine();
    void pathCompletionReplacesOnlySegment();
    void typedPathCompletionReplacesSegment();
    void pathWithSpaceReplacesWholeSegment();
    void nonPathStringReplacesOnlyWord_data();
    void nonPathStringReplacesOnlyWord();
    void evalResultAfterTabClosed();
    void evalAcceptGoesToEvaluatedEditor();
    void evalAgainWhilePending();
    void evalAcceptReplacesEvaluatedRange();
    void evalAcceptSkipsEditedRange();
    void evalRefusesColumnSelection();
    void evalRefusesMultipleSelections();
};

// QA: `int r = total / 2; cou` + "counter" gave `int r = total /counter`.
void TestA3CompletionEval::completionAfterDivisionKeepsLine()
{
    const QString head = QStringLiteral("int counter = 0;\n");
    QCOMPARE(acceptAtEnd(head + QStringLiteral("int r = total / 2; co"), QStringLiteral("u"),
                         QStringLiteral("counter")),
             head + QStringLiteral("int r = total / 2; counter"));
    // No spaces around the operator: still only the word after it.
    QCOMPARE(acceptAtEnd(head + QStringLiteral("x = total/obj.co"), QStringLiteral("u"),
                         QStringLiteral("counter")),
             head + QStringLiteral("x = total/obj.counter"));
}

void TestA3CompletionEval::completionAfterLineCommentKeepsLine()
{
    const QString head = QStringLiteral("int counter = 0;\n");
    QCOMPARE(acceptAtEnd(head + QStringLiteral("x = 1; // ratio co"), QStringLiteral("u"),
                         QStringLiteral("counter")),
             head + QStringLiteral("x = 1; // ratio counter"));
}

void TestA3CompletionEval::completionAfterUrlKeepsLine()
{
    const QString head = QStringLiteral("int counter = 0;\n");
    QCOMPARE(acceptAtEnd(head + QStringLiteral("fetch(\"http://example.com/api\"); co"), QStringLiteral("u"),
                         QStringLiteral("counter")),
             head + QStringLiteral("fetch(\"http://example.com/api\"); counter"));
    // Inside an open string, a URL earlier in it is not the token either.
    QCOMPARE(acceptAtEnd(head + QStringLiteral("s = \"see http://x.org/a then co"), QStringLiteral("u"),
                         QStringLiteral("counter")),
             head + QStringLiteral("s = \"see http://x.org/a then counter"));
}

// The '/' rule exists for paths: in a quoted path (one gatherCompletions
// completes as a path) the segment after the last '/' is replaced, including
// characters that are not word characters.
void TestA3CompletionEval::pathCompletionReplacesOnlySegment()
{
    const QString head = QStringLiteral("int core_library = 0;\n");
    QCOMPARE(acceptAtEnd(head + QStringLiteral("#include \"src/c"), QStringLiteral("o"), QStringLiteral("core/")),
             head + QStringLiteral("#include \"src/core/"));
    QCOMPARE(acceptAtEnd(head + QStringLiteral("#include \"./src/core-l"), QStringLiteral("i"),
                         QStringLiteral("core-lib/")),
             head + QStringLiteral("#include \"./src/core-lib/"));
}

// Gate round 1, M1: a path string may hold spaces. gatherPathCompletions
// reads the whole quoted text as the path, so the segment runs from the last
// '/' even across a space: `"../My Do` + "My Documents/" gave
// `"../My My Documents/`.
void TestA3CompletionEval::pathWithSpaceReplacesWholeSegment()
{
    regression::TempDir tmp;
    QVERIFY(tmp.isValid());
    QVERIFY(QDir(tmp.path()).mkpath(QStringLiteral("My Documents")));
    QVERIFY(QDir(tmp.path()).mkpath(QStringLiteral("sub")));
    const QString oldCwd = QDir::currentPath();
    QVERIFY(QDir::setCurrent(tmp.filePath(QStringLiteral("sub"))));
    EditorFixture f(QStringLiteral("x = \"../My Do"));
    moveTo(f.editor, f.editor->textLength());
    typeText(f.editor, QStringLiteral("c"));
    const bool shown = QTest::qWaitFor([&]() { return popupOf(f.editor) && popupOf(f.editor)->isVisible(); }, 3000);
    QDir::setCurrent(oldCwd);
    QVERIFY(shown);
    QCOMPARE(popupOf(f.editor)->selectedCompletion(), QStringLiteral("My Documents/"));
    popupOf(f.editor)->acceptCurrent();
    QCOMPARE(f.editor->toPlainText(), QStringLiteral("x = \"../My Documents/"));
}

// Gate round 1, m1: in a string that is not a path (or one opened by a prose
// apostrophe, or after escaped quotes) only the word is replaced.
void TestA3CompletionEval::nonPathStringReplacesOnlyWord_data()
{
    QTest::addColumn<QString>("line");
    QTest::addColumn<QString>("expected");
    QTest::newRow("apostrophe in comment") << QStringLiteral("// it's total/obj.co")
                                           << QStringLiteral("// it's total/obj.counter");
    QTest::newRow("escaped quotes") << QStringLiteral("s = \"say \\\"hi\\\" t/obj.co")
                                    << QStringLiteral("s = \"say \\\"hi\\\" t/obj.counter");
    QTest::newRow("url in string") << QStringLiteral("u = \"http://x.org/a-co")
                                   << QStringLiteral("u = \"http://x.org/a-counter");
}

void TestA3CompletionEval::nonPathStringReplacesOnlyWord()
{
    QFETCH(QString, line);
    QFETCH(QString, expected);
    const QString head = QStringLiteral("int counter = 0;\n");
    QCOMPARE(acceptAtEnd(head + line, QStringLiteral("u"), QStringLiteral("counter")), head + expected);
}

// End to end: the path candidates gatherPathCompletions lists for a relative
// path, accepted from the popup, replace only the segment after the '/'.
void TestA3CompletionEval::typedPathCompletionReplacesSegment()
{
    regression::TempDir tmp;
    QVERIFY(tmp.isValid());
    QVERIFY(QDir(tmp.path()).mkpath(QStringLiteral("src/core-lib")));
    const QString oldCwd = QDir::currentPath();
    QVERIFY(QDir::setCurrent(tmp.path()));
    EditorFixture f(QStringLiteral("#include \"./src/core-l"));
    moveTo(f.editor, f.editor->textLength());
    typeText(f.editor, QStringLiteral("i"));
    const bool shown = QTest::qWaitFor([&]() { return popupOf(f.editor) && popupOf(f.editor)->isVisible(); }, 3000);
    QDir::setCurrent(oldCwd);
    QVERIFY(shown);
    QCOMPARE(popupOf(f.editor)->selectedCompletion(), QStringLiteral("core-lib/"));
    popupOf(f.editor)->acceptCurrent();
    QCOMPARE(f.editor->toPlainText(), QStringLiteral("#include \"./src/core-lib/"));
}

// QA (crash): the result widget died with the closed tab, and the endpoint's
// refusal then called hide() through the dangling pointer (ASan
// heap-use-after-free at mainwindow.cpp:206). A late result or error must
// touch no other tab, and Evaluate Selection must work again.
void TestA3CompletionEval::evalResultAfterTabClosed()
{
    EvalWindow w;
    QVERIFY(w.ready());
    QVERIFY(w.evaluateIn(w.a, 0, 5));
    QVERIFY(w.a->findChild<EvalResultWidget *>());
    QVERIFY(w.mw.closeFile(w.indexOf(w.a)));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(w.a.isNull());

    // Closing the evaluated tab cancels its request: the closed port's
    // refusal is never reported.
    QSignalSpy errors(w.evaluator, &LLMEvaluator::errorOccurred);
    QTest::qWait(500);
    QCOMPARE(errors.count(), 0);
    emit w.evaluator->resultReady(QStringLiteral("STALE"));
    emit w.evaluator->errorOccurred(QStringLiteral("late"));
    QCOMPARE(w.b->toPlainText(), QStringLiteral("other text"));
    for (EvalResultWidget *r : w.b->findChildren<EvalResultWidget *>())
        QVERIFY(r->isHidden());

    QVERIFY(w.evaluateIn(w.b, 0, 5));
    EvalResultWidget *r = w.b->findChild<EvalResultWidget *>();
    QVERIFY(r);
    QVERIFY(!r->isHidden());
    emit w.evaluator->resultReady(QStringLiteral("OTHER"));
    emit r->accepted(r->result());
    QCOMPARE(w.b->toPlainText(), QStringLiteral("OTHER text"));
}

// The accepted result goes into the editor whose selection was evaluated,
// even when another tab is current by then.
void TestA3CompletionEval::evalAcceptGoesToEvaluatedEditor()
{
    EvalWindow w;
    QVERIFY(w.ready());
    QVERIFY(w.evaluateIn(w.a, 0, 5));
    w.mw.setCurrentTabIndex(w.indexOf(w.b));
    emit w.evaluator->resultReady(QStringLiteral("IMPROVED"));
    EvalResultWidget *r = w.a->findChild<EvalResultWidget *>();
    QVERIFY(r);
    emit r->accepted(r->result());
    QCOMPARE(w.b->toPlainText(), QStringLiteral("other text"));
    QCOMPARE(w.a->toPlainText(), QStringLiteral("IMPROVED beta"));
}

// A second evaluation, or a reject, while a request is pending cancels it
// quietly. QNetworkReply::abort() emits finished() synchronously: cancel()
// reported "Operation canceled" as an error, which hid the new evaluation's
// panel, and then called deleteLater() through the pointer the slot cleared.
void TestA3CompletionEval::evalAgainWhilePending()
{
    EvalWindow w;
    QVERIFY(w.ready());
    QSignalSpy errors(w.evaluator, &LLMEvaluator::errorOccurred);
    QVERIFY(w.evaluateIn(w.a, 0, 5));
    QVERIFY(w.evaluateIn(w.a, 6, 10));
    EvalResultWidget *r = w.a->findChild<EvalResultWidget *>();
    QVERIFY(r);
    QCOMPARE(errors.count(), 0);
    QVERIFY(!r->isHidden());
    emit w.evaluator->resultReady(QStringLiteral("BETA"));
    emit r->accepted(r->result());
    QCOMPARE(w.a->toPlainText(), QStringLiteral("alpha BETA"));

    QVERIFY(w.evaluateIn(w.a, 0, 5));
    emit r->rejected();
    QVERIFY(r->isHidden());
    QCOMPARE(errors.count(), 0);
    QTest::qWait(300);
    QCOMPARE(w.a->toPlainText(), QStringLiteral("alpha BETA"));
    QCOMPARE(w.b->toPlainText(), QStringLiteral("other text"));
}

// Gate round 1, m2: the result replaces the evaluated range, wherever the
// caret is when it is accepted (it was inserted at the caret).
void TestA3CompletionEval::evalAcceptReplacesEvaluatedRange()
{
    EvalWindow w;
    QVERIFY(w.ready());
    QVERIFY(w.evaluateIn(w.a, 0, 5));
    moveTo(w.a, 10);
    emit w.evaluator->resultReady(QStringLiteral("IMPROVED"));
    EvalResultWidget *r = w.a->findChild<EvalResultWidget *>();
    QVERIFY(r);
    emit r->accepted(r->result());
    QCOMPARE(w.a->toPlainText(), QStringLiteral("IMPROVED beta"));
}

// If the evaluated text was edited meanwhile, the result is not applied.
void TestA3CompletionEval::evalAcceptSkipsEditedRange()
{
    EvalWindow w;
    QVERIFY(w.ready());
    QVERIFY(w.evaluateIn(w.a, 0, 5));
    w.a->replaceRange(0, 5, QStringLiteral("ALPHA"), false);
    emit w.evaluator->resultReady(QStringLiteral("IMPROVED"));
    EvalResultWidget *r = w.a->findChild<EvalResultWidget *>();
    QVERIFY(r);
    emit r->accepted(r->result());
    QCOMPARE(w.a->toPlainText(), QStringLiteral("ALPHA beta"));
    QVERIFY(r->isHidden());
}

// Gate round 2, N1: only a single stream selection is evaluated. A column
// selection's stored stream range covered unselected cells: `ab\ncd\nef`,
// column a/c, result "Q" gave `Qd\nef`.
void TestA3CompletionEval::evalRefusesColumnSelection()
{
    EvalWindow w;
    QVERIFY(w.ready());
    w.mw.setCurrentTabIndex(w.indexOf(w.a));
    setEditorText(w.a, QStringLiteral("ab\ncd\nef"));
    w.a->setFocus();
    moveTo(w.a, 0);
    keyChord(w.a, Qt::Key_Down, Qt::AltModifier | Qt::ShiftModifier);
    keyChord(w.a, Qt::Key_Right, Qt::AltModifier | Qt::ShiftModifier);
    QVERIFY(w.a->isColumnSelectionActive());
    QVERIFY(QMetaObject::invokeMethod(&w.mw, "evaluateSelection", Qt::DirectConnection));
    const QString message = w.mw.statusBar()->currentMessage();
    EvalResultWidget *r = w.a->findChild<EvalResultWidget *>();
    const bool shown = r && !r->isHidden();
    emit w.evaluator->resultReady(QStringLiteral("Q"));
    if (r) emit r->accepted(r->result());
    QCOMPARE(w.a->toPlainText(), QStringLiteral("ab\ncd\nef"));
    QVERIFY2(!shown, "no evaluation is shown for a column selection");
    QVERIFY2(message.contains(QStringLiteral("single")), qPrintable(message));
}

// Several selections (select all occurrences) sent "aaaa" and replaced only
// the main selection.
void TestA3CompletionEval::evalRefusesMultipleSelections()
{
    EvalWindow w;
    QVERIFY(w.ready());
    w.mw.setCurrentTabIndex(w.indexOf(w.a));
    setEditorText(w.a, QStringLiteral("aa x aa y"));
    selectRange(w.a, 0, 2);
    w.a->selectAllOccurrences();
    QVERIFY(w.a->hasMultipleCursors());
    QVERIFY(QMetaObject::invokeMethod(&w.mw, "evaluateSelection", Qt::DirectConnection));
    const QString message = w.mw.statusBar()->currentMessage();
    EvalResultWidget *r = w.a->findChild<EvalResultWidget *>();
    const bool shown = r && !r->isHidden();
    emit w.evaluator->resultReady(QStringLiteral("ZZ"));
    if (r) emit r->accepted(r->result());
    QCOMPARE(w.a->toPlainText(), QStringLiteral("aa x aa y"));
    QVERIFY2(!shown, "no evaluation is shown for several selections");
    QVERIFY2(message.contains(QStringLiteral("single")), qPrintable(message));
}

PRIMEEDIT_REGRESSION_MAIN(TestA3CompletionEval)
#include "test_a3_completion_eval.moc"
