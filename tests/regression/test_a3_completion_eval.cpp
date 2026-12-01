// A3 QA findings.
// 1. Accepting a completion replaced the text back to the last '/' anywhere on
//    the line (division, a // comment, a URL), not only a '/' of the path
//    being completed.
#include "support.h"

#include "core/document.h"
#include "editor_driver.h"
#include "ui/completionpopup.h"
#include "ui/editor.h"

#include <QDir>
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

// The '/' rule exists for paths: in a quoted path the segment after the last
// '/' is replaced, including characters that are not word characters.
void TestA3CompletionEval::pathCompletionReplacesOnlySegment()
{
    const QString head = QStringLiteral("int core_library = 0;\n");
    QCOMPARE(acceptAtEnd(head + QStringLiteral("#include \"src/c"), QStringLiteral("o"), QStringLiteral("core/")),
             head + QStringLiteral("#include \"src/core/"));
    QCOMPARE(acceptAtEnd(head + QStringLiteral("#include \"src/core-l"), QStringLiteral("i"),
                         QStringLiteral("core-lib/")),
             head + QStringLiteral("#include \"src/core-lib/"));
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

PRIMEEDIT_REGRESSION_MAIN(TestA3CompletionEval)
#include "test_a3_completion_eval.moc"
