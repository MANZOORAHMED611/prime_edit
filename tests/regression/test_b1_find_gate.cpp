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

    // ---- M2: an empty match at the end of the document wraps --------------
    void regexEmptyMatchAtEndWraps()
    {
        MainWindow mw;
        mw.show();
        Editor *editor = mw.currentEditor();
        SearchDialog *dialog = searchDialog(mw);
        QVERIFY(useRegex(dialog));
        const struct {
            QString text, pattern;
            int caret;
            QList<Range> expected;
        } cases[] = {
            {"a\r\nb\r\nc", "$", 0, {{1, 1}, {4, 4}, {7, 7}, {1, 1}}},
            {"a\nb", "$", 0, {{1, 1}, {3, 3}, {1, 1}}},
            {"ab cd", "\\b", 4, {{5, 5}, {0, 0}, {2, 2}}},
            {"abc", "x*", 2, {{3, 3}, {0, 0}, {1, 1}}},
        };
        for (const auto &c : cases) {
            setEditorText(editor, c.text);
            moveTo(editor, c.caret);
            dialog->setSearchText(c.pattern);
            QList<Range> found;
            for (int i = 0; i < c.expected.size(); ++i) {
                emit dialog->findNext();
                found << editor->selectionRange();
            }
            QString got;
            for (const Range &r : found)
                got += QStringLiteral("[%1,%2) ").arg(r.first).arg(r.second);
            QString shown = c.text;
            shown.replace('\r', QStringLiteral("\\r")).replace('\n', QStringLiteral("\\n"));
            QVERIFY2(found == c.expected, qPrintable(c.pattern + " in \"" + shown + "\": got " + got));
        }
    }
    // Without wrap, the end of the document is the end: nothing more is found.
    void regexEmptyMatchAtEndWithoutWrapStops()
    {
        MainWindow mw;
        mw.show();
        Editor *editor = mw.currentEditor();
        setEditorText(editor, QStringLiteral("a\nb"));
        moveTo(editor, 2);
        SearchDialog *dialog = searchDialog(mw);
        QVERIFY(useRegex(dialog));
        QVERIFY(setOption(dialog, QStringLiteral("Wrap ar&ound"), false));
        dialog->setSearchText(QStringLiteral("$"));
        emit dialog->findNext();
        QCOMPARE(editor->selectionRange(), Range(3, 3));
        mw.statusBar()->clearMessage();
        emit dialog->findNext();
        QCOMPARE(editor->selectionRange(), Range(3, 3));
        QVERIFY(mw.statusBar()->currentMessage().contains(QStringLiteral("Can't find")));
    }

    // ---- M3: whole word and \b use Unicode word characters ----------------
    // Find Next, Count, Mark and Replace All agree, in Normal and Regex mode.
    void unicodeWholeWordAgreesAcrossActions_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("word");
        QTest::addColumn<bool>("regex");
        QTest::addColumn<Range>("found");  // (0,0): no match
        QTest::addColumn<int>("count");
        QTest::addColumn<QString>("replaced");
        const QString arabic = QStringLiteral("قرأت كتاب اليوم");
        const QString arabicX = QStringLiteral("قرأت X اليوم");
        const QString partial = QStringLiteral("كتا");
        const QString book = QStringLiteral("كتاب");
        for (bool regex : {false, true}) {
            const char *mode = regex ? "regex" : "normal";
            QTest::addRow("arabic %s", mode) << arabic << book << regex << Range(5, 9) << 1 << arabicX;
            // A combining mark (tanween) is part of its word, as in Scintilla.
            QTest::addRow("arabic mark %s", mode) << QStringLiteral("كتابٌ كتاب") << book << regex << Range(6, 10)
                                                  << 1 << QStringLiteral("كتابٌ X");
            QTest::addRow("arabic part %s", mode) << arabic << partial << regex << Range(0, 0) << 0 << arabic;
            QTest::addRow("accented %s", mode) << QStringLiteral("café cafés") << QStringLiteral("café") << regex
                                               << Range(0, 4) << 1 << QStringLiteral("X cafés");
            QTest::addRow("guillemets %s", mode) << QStringLiteral("«ab» abc") << QStringLiteral("ab") << regex
                                                 << Range(1, 3) << 1 << QStringLiteral("«X» abc");
        }
    }
    void unicodeWholeWordAgreesAcrossActions()
    {
        QFETCH(QString, text);
        QFETCH(QString, word);
        QFETCH(bool, regex);
        QFETCH(Range, found);
        QFETCH(int, count);
        QFETCH(QString, replaced);
        MainWindow mw;
        mw.show();
        Editor *editor = mw.currentEditor();
        setEditorText(editor, text);
        moveTo(editor, 0);
        SearchDialog *dialog = searchDialog(mw);
        QVERIFY(setOption(dialog, regex ? QStringLiteral("Regular &expression") : QStringLiteral("&Normal"), true));
        QVERIFY(setOption(dialog, QStringLiteral("Match &whole word only"), true));
        dialog->setSearchText(word);
        dialog->setReplaceText(QStringLiteral("X"));
        emit dialog->findNext();
        QCOMPARE(editor->selectionRange(), found);
        QCOMPARE(messageBoxFrom([dialog]() { emit dialog->countRequested(); }),
                 QStringLiteral("%1 matches found").arg(count));
        emit dialog->markAll();
        QCOMPARE(editor->markCount(), count);
        emit dialog->replaceAll();
        QCOMPARE(editor->toPlainText(), replaced);
    }
    void regexWordClassIsUnicode()
    {
        SearchEngine::Options regex;
        regex.mode = SearchEngine::Regex;
        SearchEngine engine;
        QCOMPARE(engine.matchCount(QStringLiteral("café naïve"), QStringLiteral("\\w+"), regex), 2);
        QCOMPARE(engine.matchCount(QStringLiteral("كتاب جديد"), QStringLiteral("\\w+"), regex), 2);
    }
};

PRIMEEDIT_REGRESSION_MAIN(TestB1FindGate)
#include "test_b1_find_gate.moc"
