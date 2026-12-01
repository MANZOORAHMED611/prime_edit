// B1, output-gate round 1: defects found in the new Find / Replace paths
// (empty regex matches at line ends and the end of the document, Unicode
// word boundaries, backward regex search speed, "In selection" context).

#include "test_b1_find.h"

#include <QElapsedTimer>

class TestB1FindGate : public QObject
{
    Q_OBJECT

private slots:
    // ---- M1: an empty regex match never lands inside a \r\n ---------------
    void regexFindNextStepsOverCrLf()
    {
        MainWindow mw;
        mw.show();
        Editor *editor = mw.currentEditor();
        setEditorText(editor, QStringLiteral("a\r\nb\r\nc"));
        QCOMPARE(editor->rawText(), QStringLiteral("a\r\nb\r\nc"));
        moveTo(editor, 0);
        SearchDialog *dialog = searchDialog(mw);
        QVERIFY(useRegex(dialog));
        dialog->setSearchText(QStringLiteral("$"));
        QList<Range> found;
        for (int i = 0; i < 3; ++i) {
            emit dialog->findNext();
            found << editor->selectionRange();
        }
        QCOMPARE(found, (QList<Range>{{1, 1}, {4, 4}, {7, 7}}));
    }
    void regexCountAndReplaceAllSkipCrLfMiddles()
    {
        MainWindow mw;
        mw.show();
        Editor *editor = mw.currentEditor();
        setEditorText(editor, QStringLiteral("a\r\nb\r\nc"));
        SearchDialog *dialog = searchDialog(mw);
        QVERIFY(useRegex(dialog));
        dialog->setSearchText(QStringLiteral("$"));
        dialog->setReplaceText(QStringLiteral("X"));
        QCOMPARE(messageBoxFrom([dialog]() { emit dialog->countRequested(); }), QStringLiteral("3 matches found"));
        emit dialog->replaceAll();
        QCOMPARE(editor->rawText(), QStringLiteral("aX\r\nbX\r\ncX"));
    }
};

PRIMEEDIT_REGRESSION_MAIN(TestB1FindGate)
#include "test_b1_find_gate.moc"
