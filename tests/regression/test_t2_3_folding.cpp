// T2.3 (spec D2): folding is view-only. A fold hides its body lines (today
// QTextBlock::setVisible) and never removes or inserts text, so Save
// writes the full file. Any cursor, selection, Find, Go to Line or multi-cursor
// that reaches hidden text unfolds it first; removing a header shows its body;
// undo that re-creates hidden text leaves it visible.
#include "support.h"

#include "core/document.h"
#include "core/session.h"
#include "editor_driver.h"
#include "ui/editor.h"
#include "ui/mainwindow.h"

namespace {

// Block 0 is the header; blocks 1-3 are its body; block 4 follows the fold.
const QString kSource = QStringLiteral("int foo() {\n  foo();\n  bar();\n}\nend\n");

bool allBlocksVisible(Editor *editor)
{
    for (int line = 1; line <= editor->lineCount(); ++line) {
        if (!editor->isLineVisible(line))
            return false;
    }
    return true;
}

// The document's text is the opened text: the fold changed only the view.
void bindSource(Document &doc, const QString &text)
{
    doc.setText(text);
    doc.setLanguage(QStringLiteral("cpp"));
    doc.setModified(false);
}

} // namespace

class TestT23Folding : public QObject
{
    Q_OBJECT

private slots:
    void foldIsViewOnly()
    {
        Document doc;
        bindSource(doc, kSource);
        Editor editor(&doc);
        editor.show();

        editor.foldAt(0);

        QVERIFY(editor.isFoldedLine(0));
        QCOMPARE(editor.rawText(), kSource);
        QVERIFY(editor.isLineVisible(1));
        QVERIFY(!editor.isLineVisible(2));
        QVERIFY(!editor.isLineVisible(4));
        QVERIFY(editor.isLineVisible(5));
        QVERIFY2(!editor.canUndo(), "folding created an undo entry");
        QVERIFY(!contentModified(&editor));
        QVERIFY(!doc.isModified());

        editor.unfoldAt(0);
        QVERIFY(!editor.isFoldedLine(0));
        QVERIFY(allBlocksVisible(&editor));
        QCOMPARE(editor.rawText(), kSource);
    }

    void foldTypeSaveKeepsFullText()
    {
        regression::TempDir tmp;
        QVERIFY(tmp.isValid());
        const QString path = tmp.filePath(QStringLiteral("fold.cpp"));
        QVERIFY(regression::writeBytes(path, kSource.toUtf8()));

        MainWindow window;
        window.show();
        Editor *editor = window.openFile(path);
        QVERIFY(editor);
        editor->foldAt(0);
        QVERIFY(editor->isFoldedLine(0));

        moveTo(editor, editor->textLength());
        typeText(editor, QStringLiteral("x"));
        window.saveFile();

        QCOMPARE(regression::readBytes(path), (kSource + QLatin1Char('x')).toUtf8());
        QVERIFY2(editor->isFoldedLine(0), "typing outside the fold must not unfold it");
    }

    void findInsideFoldUnfoldsBeforeReplace()
    {
        Document doc;
        bindSource(doc, kSource);
        Editor editor(&doc);
        editor.show();
        editor.foldAt(0);

        QVERIFY(editor.findNext(QStringLiteral("bar()")));
        QVERIFY2(editor.isLineVisible(3), "the Find match is still hidden");
        QVERIFY(!editor.isFoldedLine(0));
        editor.replaceSelection(QStringLiteral("baz()"));
        QCOMPARE(editor.rawText(), QString(kSource).replace(QStringLiteral("bar()"), QStringLiteral("baz()")));
    }

    void replaceAllInsideFoldUnfolds()
    {
        Document doc;
        bindSource(doc, kSource);
        Editor editor(&doc);
        editor.show();
        editor.foldAt(0);

        QCOMPARE(editor.replaceAll(QStringLiteral("bar()"), QStringLiteral("baz()")), 1);
        QVERIFY2(editor.isLineVisible(3), "Replace All edited hidden text");
        QCOMPARE(editor.rawText(), QString(kSource).replace(QStringLiteral("bar()"), QStringLiteral("baz()")));
    }

    void goToLineInsideFoldUnfolds()
    {
        Document doc;
        bindSource(doc, kSource);
        Editor editor(&doc);
        editor.show();
        editor.foldAt(0);

        editor.goToLine(3);
        QCOMPARE(editor.lineText(editor.currentLine()), QStringLiteral("  bar();"));
        QVERIFY2(editor.isLineVisible(editor.currentLine()), "Go to Line left the cursor in hidden text");
        QVERIFY(!editor.isFoldedLine(0));
    }

    // A programmatic caret move (QTextCursor::Down before the facade port)
    // does land in a hidden block.
    void cursorEnteringHiddenBlockUnfolds()
    {
        Document doc;
        bindSource(doc, kSource);
        Editor editor(&doc);
        editor.show();
        editor.foldAt(0);

        moveTo(&editor, editor.positionFromLine(2));
        QCOMPARE(editor.lineText(editor.currentLine()), QStringLiteral("  foo();"));
        QVERIFY(editor.isLineVisible(editor.currentLine()));
        QVERIFY(allBlocksVisible(&editor));
    }

    void multiCursorInsideFoldUnfoldsBeforeEdit()
    {
        Document doc;
        bindSource(doc, kSource);
        Editor editor(&doc);
        editor.show();
        editor.foldAt(0);

        selectRange(&editor, 4, 7); // "foo" on the header line
        editor.selectAllOccurrences();
        QVERIFY(editor.hasMultipleCursors());
        QVERIFY2(editor.isLineVisible(2), "a multi-cursor sits in hidden text");

        typeText(&editor, QStringLiteral("q"));
        QCOMPARE(editor.rawText(), QStringLiteral("int q() {\n  q();\n  bar();\n}\nend\n"));
    }

    void backspaceRemovingHeaderShowsBody()
    {
        Document doc;
        bindSource(doc, QStringLiteral("start\n") + kSource);
        Editor editor(&doc);
        editor.show();
        editor.foldAt(1);
        QVERIFY(editor.isFoldedLine(1));

        moveTo(&editor, editor.positionFromLine(2));
        keyChord(&editor, Qt::Key_Backspace); // joins the header onto "start"

        QCOMPARE(editor.rawText(), QStringLiteral("start") + kSource);
        QVERIFY2(allBlocksVisible(&editor), "the body of a removed header is still hidden");
    }

    void deleteLineRemovingHeaderShowsBody()
    {
        Document doc;
        bindSource(doc, QStringLiteral("start\n") + kSource);
        Editor editor(&doc);
        editor.show();
        editor.foldAt(1);

        moveTo(&editor, editor.positionFromLine(2));
        editor.deleteLine();

        QCOMPARE(editor.rawText(), QStringLiteral("start\n  foo();\n  bar();\n}\nend\n"));
        QVERIFY2(allBlocksVisible(&editor), "the body of a deleted header is still hidden");
    }

    // A command that edits through its own cursor (replaceRange) bypasses the
    // cursor rule. Undoing its removal re-creates the hidden text, which must
    // be visible and no longer folded.
    void undoRecreatingHiddenTextLeavesItVisible()
    {
        Document doc;
        bindSource(doc, kSource);
        Editor editor(&doc);
        editor.show();
        editor.foldAt(0);

        const int headerEnd = editor.positionFromLine(1) + editor.lineLength(1);
        const int lastEnd = editor.positionFromLine(4) + editor.lineLength(4);
        editor.replaceRange(headerEnd, lastEnd, QString(), false);
        QCOMPARE(editor.rawText(), QStringLiteral("int foo() {\nend\n"));

        undo(&editor);
        QCOMPARE(editor.rawText(), kSource);
        QVERIFY2(allBlocksVisible(&editor), "undo re-created hidden text");
        QVERIFY(!editor.isFoldedLine(0));
    }

    // AM-8: an edit made away from the caret (replaceCharacters leaves the
    // caret where it is) inside a fold must still reveal the edited text.
    void editOutsideCaretInsideFoldRevealsIt()
    {
        Document doc;
        bindSource(doc, kSource);
        Editor editor(&doc);
        editor.show();
        editor.foldAt(0);

        editor.replaceCharacters({14}, QStringLiteral("x")); // the 'f' of "  foo();"
        QCOMPARE(editor.cursorPosition(), 0);
        QVERIFY2(editor.isLineVisible(2), "an edit outside the caret left its text hidden");
        QVERIFY(allBlocksVisible(&editor));
    }

    // Session contract: foldedRegions() is the list of header block numbers,
    // and session restore re-applies each with foldAt().
    void sessionRoundTripKeepsFoldsAndText()
    {
        regression::TempDir tmp;
        QVERIFY(tmp.isValid());
        const QString path = tmp.filePath(QStringLiteral("session.cpp"));
        const QString source = kSource + QStringLiteral("void g() {\n  g();\n}\n");
        QVERIFY(regression::writeBytes(path, source.toUtf8()));

        {
            MainWindow first;
            first.show();
            Editor *editor = first.openFile(path);
            QVERIFY(editor);
            editor->foldAt(0);
            editor->foldAt(5);
            QCOMPARE(editor->foldedRegions(), QList<int>({0, 5}));
            Session::instance().saveSession(QStringLiteral("t2_3_folds"), &first);
        }

        MainWindow second;
        second.show();
        Session::instance().loadSession(QStringLiteral("t2_3_folds"), &second);
        Editor *restored = nullptr;
        for (Editor *e : second.allEditors()) {
            if (e->document() && e->document()->filePath() == path)
                restored = e;
        }
        QVERIFY(restored);
        QCOMPARE(restored->foldedRegions(), QList<int>({0, 5}));
        QVERIFY(!restored->isLineVisible(2));
        QVERIFY(!restored->isLineVisible(7));
        QCOMPARE(restored->rawText(), source);
    }
};

PRIMEEDIT_REGRESSION_MAIN(TestT23Folding)

#include "test_t2_3_folding.moc"
