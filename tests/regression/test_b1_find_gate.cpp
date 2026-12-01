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
        // Notepad++ (Scintilla): a word edge is any change of character class
        // (word, punctuation, space), so punctuation at the pattern's edge
        // needs a different class next to it, not a non-word character.
        QTest::addRow("punct end") << QStringLiteral("foo.bar") << QStringLiteral("foo.") << false << Range(0, 4)
                                   << 1 << QStringLiteral("Xbar");
        QTest::addRow("punct start") << QStringLiteral("a#x") << QStringLiteral("#x") << false << Range(1, 3) << 1
                                     << QStringLiteral("aX");
        QTest::addRow("punct run") << QStringLiteral("foo..") << QStringLiteral("foo.") << false << Range(0, 0) << 0
                                   << QStringLiteral("foo..");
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

    // ---- M4: regex Find Previous looks back from the caret ----------------
    // One press on a 20 MB document costs about what Find Next does, not a
    // scan of every match from the start. The time is asserted only in
    // Release builds without sanitizers (PRIMEEDIT_TIMING_ASSERTS).
    void regexFindPreviousIsFastOnALargeDocument()
    {
        MainWindow mw;
        mw.show();
        Editor *editor = mw.currentEditor();
        const QString line = QStringLiteral("lorem ipsum dolor sit amet consectetur adipiscing elit sed do 12345\n");
        QString big;
        big.reserve(20100000);
        big += QStringLiteral("NEEDLE\n");  // the only NEEDLE, 20 MB before the end
        while (big.size() < 20000000)
            big += line;
        setEditorText(editor, big);
        const int end = editor->textLength();
        SearchDialog *dialog = searchDialog(mw);
        QVERIFY(useRegex(dialog));
        const struct {
            QString pattern;
            Range expected;
        } cases[] = {
            {"ipsum", {end - int(line.size()) + 6, end - int(line.size()) + 11}},
            {"\\w+", {end - 6, end - 1}},
            {".", {end - 2, end - 1}},
            {"NEEDLE", {0, 6}},
        };
        for (const auto &c : cases) {
            dialog->setSearchText(c.pattern);
            moveTo(editor, end);
            QElapsedTimer timer;
            timer.start();
            emit dialog->findPrevious();
            const qint64 ms = timer.elapsed();
            QCOMPARE(editor->selectionRange(), c.expected);
            qInfo("Find Previous %s from the end of 20 MB: %lld ms", qPrintable(c.pattern), ms);
#ifdef PRIMEEDIT_TIMING_ASSERTS
            QVERIFY2(ms <= 250, qPrintable(QStringLiteral("%1 took %2 ms").arg(c.pattern).arg(ms)));
#endif
        }
    }
    // A window with no line start near it still starts near the caret: one
    // 20 MB line, or lines ended by \r alone. Measured in SearchEngine: on a
    // single 20 MB line the editor's own position conversions and Scintilla
    // layout cost about a second per selection, with or without a search.
    void regexFindPreviousIsFastWithoutLineFeeds()
    {
        const QString words = QStringLiteral("lorem ipsum dolor sit amet consectetur adipiscing elit sed do 12345");
        SearchEngine::Options backward;
        backward.mode = SearchEngine::Regex;
        backward.searchBackward = true;
        SearchEngine engine;
        for (const QString &ending : {QStringLiteral(" "), QStringLiteral("\r")}) {
            QString big;
            big.reserve(20100000);
            while (big.size() < 20000000)
                big += words + ending;
            const int end = int(big.size());
            for (const QString &pattern : {QStringLiteral("ipsum"), QStringLiteral(".")}) {
                QElapsedTimer timer;
                timer.start();
                const SearchEngine::Match match = engine.findMatch(big, end, pattern, backward);
                const qint64 ms = timer.elapsed();
                // . matches the trailing space but not a \r
                const int last = ending == "\r" ? end - 2 : end - 1;
                const int start = pattern == "." ? last : end - int(words.size()) + 5;
                QCOMPARE(match.start, start);
                qInfo("Find Previous %s, line end %s: %lld ms", qPrintable(pattern),
                      ending == "\r" ? "CR" : "none", ms);
#ifdef PRIMEEDIT_TIMING_ASSERTS
                QVERIFY2(ms <= 50, qPrintable(QStringLiteral("%1 took %2 ms").arg(pattern).arg(ms)));
#endif
            }
        }
    }
    // The last match that ends at or before the caret: [0,2) for "aa" in
    // "aaaa" from 3, never [2,4) across the caret (the matches run as they do
    // from the top, so [1,3) is not one of them). Lookbehind sees the text
    // before the match.
    void regexFindPreviousNearestBeforeTheCaret()
    {
        MainWindow mw;
        mw.show();
        Editor *editor = mw.currentEditor();
        SearchDialog *dialog = searchDialog(mw);
        QVERIFY(useRegex(dialog));
        setEditorText(editor, QStringLiteral("aaaa"));
        moveTo(editor, 3);
        dialog->setSearchText(QStringLiteral("aa"));
        emit dialog->findPrevious();
        QCOMPARE(editor->selectionRange(), Range(0, 2));
        emit dialog->findPrevious();
        QCOMPARE(editor->selectionRange(), Range(2, 4));  // nothing before 0: wraps to the last
        setEditorText(editor, QStringLiteral("xa ya"));
        moveTo(editor, 5);
        dialog->setSearchText(QStringLiteral("(?<=x)a"));
        emit dialog->findPrevious();
        QCOMPARE(editor->selectionRange(), Range(1, 2));
    }

    // ---- m1: "In selection" matches with the text around the selection ----
    // ^ and lookbehind see the whole document, not the selection cut out.
    void inSelectionKeepsTheSurroundingContext()
    {
        MainWindow mw;
        mw.show();
        Editor *editor = mw.currentEditor();
        SearchDialog *dialog = searchDialog(mw);
        QVERIFY(useRegex(dialog));
        dialog->setInSelection(true);
        dialog->setReplaceText(QStringLiteral("Q"));
        const struct {
            QString text, pattern;
            Range selection;
            int count;
            QString replaced;
        } cases[] = {
            {"xa ab\nab", "^a", {3, 8}, 1, "xa ab\nQb"},
            {"ab ab", "(?<=a)b", {1, 5}, 2, "aQ aQ"},
        };
        for (const auto &c : cases) {
            setEditorText(editor, c.text);
            selectRange(editor, c.selection.first, c.selection.second);
            dialog->setSearchText(c.pattern);
            QCOMPARE(messageBoxFrom([dialog]() { emit dialog->countRequested(); }),
                     QStringLiteral("%1 matches found").arg(c.count));
            emit dialog->markAll();
            QCOMPARE(editor->markCount(), c.count);
            emit dialog->replaceAll();
            QCOMPARE(editor->toPlainText(), c.replaced);
        }
    }
};

PRIMEEDIT_REGRESSION_MAIN(TestB1FindGate)
#include "test_b1_find_gate.moc"
