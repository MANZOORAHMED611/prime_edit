// B1: Find / Replace regressions found by QA on 1.1.1. Every case drives the
// real MainWindow and its SearchDialog (or the incremental search bar), the
// way a user's button press does, and checks the editor's text and selection.

#include "support.h"

#include "core/searchengine.h"
#include "editor_driver.h"
#include "ui/editor.h"
#include "ui/incrementalsearchbar.h"
#include "ui/mainwindow.h"
#include "ui/searchdialog.h"

#include <QAbstractButton>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QStatusBar>
#include <QTimer>

#include <functional>

namespace {

using Range = QPair<int, int>;

// The Find dialog, created the way Search > Find creates it.
SearchDialog *searchDialog(MainWindow &mw)
{
    QMetaObject::invokeMethod(&mw, "find", Qt::DirectConnection);
    return mw.findChild<SearchDialog *>();
}

// Checks or unchecks the dialog button (check box or radio) with this caption.
bool setOption(SearchDialog *dialog, const QString &caption, bool on)
{
    for (QAbstractButton *button : dialog->findChildren<QAbstractButton *>()) {
        if (button->text() == caption) {
            button->setChecked(on);
            return true;
        }
    }
    return false;
}

bool useRegex(SearchDialog *dialog) { return setOption(dialog, QStringLiteral("Regular &expression"), true); }

// Runs action; a message box it opens is read and closed. Empty when none opened.
QString messageBoxFrom(const std::function<void()> &action)
{
    QString text;
    QTimer timer;
    timer.setInterval(10);
    QObject::connect(&timer, &QTimer::timeout, [&text]() {
        if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            text = box->text();
            box->accept();
        }
    });
    timer.start();
    action();
    timer.stop();
    return text;
}

// The incremental search bar, shown, with its line edit.
QLineEdit *incrementalEdit(MainWindow &mw)
{
    QMetaObject::invokeMethod(&mw, "showIncrementalSearch", Qt::DirectConnection);
    auto *bar = mw.findChild<IncrementalSearchBar *>();
    return bar ? bar->findChild<QLineEdit *>() : nullptr;
}

} // namespace

class TestB1FindReplace : public QObject
{
    Q_OBJECT

private slots:
    // ---- bug 1: Find Next / Previous use the dialog's options -------------
    void findNextHonoursMatchCase()
    {
        MainWindow mw;
        mw.show();
        Editor *editor = mw.currentEditor();
        setEditorText(editor, QStringLiteral("abc ABC"));
        moveTo(editor, 0);
        SearchDialog *dialog = searchDialog(mw);
        QVERIFY(setOption(dialog, QStringLiteral("Match &case"), true));
        dialog->setSearchText(QStringLiteral("ABC"));
        emit dialog->findNext();
        QCOMPARE(editor->selectionRange(), Range(4, 7));
        emit dialog->findNext();  // wraps to the same, only, match
        QCOMPARE(editor->selectionRange(), Range(4, 7));
    }
    void findNextHonoursRegex()
    {
        MainWindow mw;
        mw.show();
        Editor *editor = mw.currentEditor();
        setEditorText(editor, QStringLiteral("foo123"));
        moveTo(editor, 0);
        SearchDialog *dialog = searchDialog(mw);
        QVERIFY(useRegex(dialog));
        dialog->setSearchText(QStringLiteral("[0-9]+"));
        emit dialog->findNext();
        QCOMPARE(editor->selectionRange(), Range(3, 6));
    }
    void findNextHonoursWrapAround()
    {
        MainWindow mw;
        mw.show();
        Editor *editor = mw.currentEditor();
        setEditorText(editor, QStringLiteral("x ab y"));
        moveTo(editor, 4);  // after the only match
        SearchDialog *dialog = searchDialog(mw);
        QVERIFY(setOption(dialog, QStringLiteral("Wrap ar&ound"), false));
        dialog->setSearchText(QStringLiteral("ab"));
        emit dialog->findNext();
        QCOMPARE(editor->selectionRange(), Range(4, 4));
        moveTo(editor, 0);
        emit dialog->findPrevious();  // nothing before the caret either
        QCOMPARE(editor->selectionRange(), Range(0, 0));
        QVERIFY(setOption(dialog, QStringLiteral("Wrap ar&ound"), true));
        moveTo(editor, 4);
        emit dialog->findNext();
        QCOMPARE(editor->selectionRange(), Range(2, 4));
    }
    void findNextHonoursWholeWordAndExtended()
    {
        MainWindow mw;
        mw.show();
        Editor *editor = mw.currentEditor();
        setEditorText(editor, QStringLiteral("abc ab\tx"));
        moveTo(editor, 0);
        SearchDialog *dialog = searchDialog(mw);
        QVERIFY(setOption(dialog, QStringLiteral("Match &whole word only"), true));
        dialog->setSearchText(QStringLiteral("ab"));
        emit dialog->findNext();
        QCOMPARE(editor->selectionRange(), Range(4, 6));
        QVERIFY(setOption(dialog, QStringLiteral("Match &whole word only"), false));
        QVERIFY(setOption(dialog, QStringLiteral("&Extended (\\n, \\r, \\t, \\0, \\x...)"), true));
        dialog->setSearchText(QStringLiteral("\\tx"));
        moveTo(editor, 0);
        emit dialog->findNext();
        QCOMPARE(editor->selectionRange(), Range(6, 8));
    }
    // Direction Up makes Find Next search backward; Find Previous is the
    // opposite of Find Next.
    void findNextHonoursDirection()
    {
        MainWindow mw;
        mw.show();
        Editor *editor = mw.currentEditor();
        setEditorText(editor, QStringLiteral("ab ab ab"));
        moveTo(editor, 4);
        SearchDialog *dialog = searchDialog(mw);
        dialog->setSearchText(QStringLiteral("ab"));
        QVERIFY(setOption(dialog, QStringLiteral("&Up"), true));
        emit dialog->findNext();
        QCOMPARE(editor->selectionRange(), Range(0, 2));
        moveTo(editor, 4);
        emit dialog->findPrevious();
        QCOMPARE(editor->selectionRange(), Range(6, 8));
    }
    // The bar's Next uses the bar's text, even after the dialog has existed.
    void incrementalNextUsesTheBarText()
    {
        MainWindow mw;
        mw.show();
        Editor *editor = mw.currentEditor();
        setEditorText(editor, QStringLiteral("old new old new"));
        moveTo(editor, 0);
        SearchDialog *dialog = searchDialog(mw);
        dialog->setSearchText(QStringLiteral("old"));
        dialog->hide();
        QLineEdit *edit = incrementalEdit(mw);
        QVERIFY(edit);
        edit->setText(QStringLiteral("new"));
        QCOMPARE(editor->selectionRange(), Range(4, 7));
        emit mw.findChild<IncrementalSearchBar *>()->findNext();
        QCOMPARE(editor->selectionRange(), Range(12, 15));
        emit mw.findChild<IncrementalSearchBar *>()->findPrevious();
        QCOMPARE(editor->selectionRange(), Range(4, 7));
    }
    // Typing extends the match under the caret instead of skipping past it.
    void incrementalSearchExtendsTheCurrentMatch()
    {
        MainWindow mw;
        mw.show();
        Editor *editor = mw.currentEditor();
        setEditorText(editor, QStringLiteral("ab xx ab"));
        moveTo(editor, 0);
        QLineEdit *edit = incrementalEdit(mw);
        QVERIFY(edit);
        edit->setText(QStringLiteral("a"));
        QCOMPARE(editor->selectionRange(), Range(0, 1));
        edit->setText(QStringLiteral("ab"));
        QCOMPARE(editor->selectionRange(), Range(0, 2));
    }

    // ---- bug 2: regex ^ and $ match at every line --------------------------
    void regexCountMatchesEveryLineStart()
    {
        MainWindow mw;
        mw.show();
        Editor *editor = mw.currentEditor();
        setEditorText(editor, QStringLiteral("la\nlb\nlc\n"));
        SearchDialog *dialog = searchDialog(mw);
        QVERIFY(useRegex(dialog));
        dialog->setSearchText(QStringLiteral("^l"));
        const QString shown = messageBoxFrom([dialog]() { emit dialog->countRequested(); });
        QCOMPARE(shown, QStringLiteral("3 matches found"));
        emit dialog->markAll();
        QCOMPARE(editor->markCount(), 3);
        SearchEngine::Options regex;
        regex.mode = SearchEngine::Regex;
        SearchEngine engine;
        QCOMPARE(engine.findAll(editor->rawText(), QStringLiteral("^l"), regex).size(), 3);
    }
    void regexReplaceAllDollarOnEveryLine()
    {
        MainWindow mw;
        mw.show();
        Editor *editor = mw.currentEditor();
        setEditorText(editor, QStringLiteral("ab\nab\n"));
        SearchDialog *dialog = searchDialog(mw);
        QVERIFY(useRegex(dialog));
        dialog->setSearchText(QStringLiteral("b$"));
        dialog->setReplaceText(QStringLiteral("Z"));
        emit dialog->replaceAll();
        QCOMPARE(editor->toPlainText(), QStringLiteral("aZ\naZ\n"));
    }
    void regexReplaceAllEmptyLines()
    {
        MainWindow mw;
        mw.show();
        Editor *editor = mw.currentEditor();
        setEditorText(editor, QStringLiteral("x\n\ny\n"));
        SearchDialog *dialog = searchDialog(mw);
        QVERIFY(useRegex(dialog));
        dialog->setSearchText(QStringLiteral("^$"));
        dialog->setReplaceText(QStringLiteral("E"));
        emit dialog->replaceAll();
        QCOMPARE(editor->toPlainText(), QStringLiteral("x\nE\ny\n"));
    }
    // Windows line endings: $ is before the \r\n, as in Notepad++.
    void regexDollarBeforeCrLf()
    {
        SearchEngine::Options regex;
        regex.mode = SearchEngine::Regex;
        SearchEngine engine;
        QCOMPARE(engine.replaceInText(QStringLiteral("ab\r\nab\r\n"), QStringLiteral("b$"), QStringLiteral("Z"), regex),
                 QStringLiteral("aZ\r\naZ\r\n"));
        QCOMPARE(engine.matchCount(QStringLiteral("a\r\nb\r\n"), QStringLiteral("^.$"), regex), 2);
    }
    // Whole word wraps the whole pattern: "cat|dog" does not match "catalog".
    void regexWholeWordCoversEveryAlternative()
    {
        SearchEngine::Options regex;
        regex.mode = SearchEngine::Regex;
        regex.wholeWord = true;
        SearchEngine engine;
        QCOMPARE(engine.matchCount(QStringLiteral("catalog dog cat"), QStringLiteral("cat|dog"), regex), 2);
    }
    void regexFindNextAtLineStart()
    {
        MainWindow mw;
        mw.show();
        Editor *editor = mw.currentEditor();
        setEditorText(editor, QStringLiteral("one\ntwo\n\nend\n\n"));
        moveTo(editor, 0);
        SearchDialog *dialog = searchDialog(mw);
        QVERIFY(useRegex(dialog));
        dialog->setSearchText(QStringLiteral("^two"));
        emit dialog->findNext();
        QCOMPARE(editor->selectionRange(), Range(4, 7));
        dialog->setSearchText(QStringLiteral("^$"));  // each empty line in turn
        emit dialog->findNext();
        QCOMPARE(editor->selectionRange(), Range(8, 8));
        emit dialog->findNext();
        QCOMPARE(editor->selectionRange(), Range(13, 13));
    }

    // ---- bug 4: $N, ${N} and $0 in a regex replacement ---------------------
    void regexReplaceAllExpandsDollarGroups()
    {
        MainWindow mw;
        mw.show();
        Editor *editor = mw.currentEditor();
        SearchDialog *dialog = searchDialog(mw);
        QVERIFY(useRegex(dialog));
        const struct {
            QString text, find, with, expected;
        } cases[] = {
            {"key=value", "(\\w+)=(\\w+)", "$2=$1", "value=key"},
            {"key=value", "(\\w+)=(\\w+)", "\\2=\\1", "value=key"},
            {"ab cd", "\\w+", "<$0>", "<ab> <cd>"},
            {"ab", "(a)(b)", "${2}0${1}", "b0a"},
            {"ab", "(a)b", "$$1 \\$ $&", "$1 $ ab"},
            {"ab", "(a)(b)", "\\1\\n\\2\\t", "a\nb\t"},
        };
        for (const auto &c : cases) {
            setEditorText(editor, c.text);
            dialog->setSearchText(c.find);
            dialog->setReplaceText(c.with);
            emit dialog->replaceAll();
            QVERIFY2(editor->toPlainText() == c.expected, qPrintable(c.with + " -> " + editor->toPlainText()));
        }
    }
    // Outside regex mode a replacement is literal text.
    void normalReplaceAllIsLiteral()
    {
        MainWindow mw;
        mw.show();
        Editor *editor = mw.currentEditor();
        setEditorText(editor, QStringLiteral("a-a"));
        SearchDialog *dialog = searchDialog(mw);
        dialog->setSearchText(QStringLiteral("a"));
        dialog->setReplaceText(QStringLiteral("\\1$1"));
        emit dialog->replaceAll();
        QCOMPARE(editor->toPlainText(), QStringLiteral("\\1$1-\\1$1"));
    }

    // ---- bug 3: single Replace replaces only a matching selection ---------
    void replaceLeavesANonMatchingSelection()
    {
        MainWindow mw;
        mw.show();
        Editor *editor = mw.currentEditor();
        setEditorText(editor, QStringLiteral("alpha beta"));
        selectRange(editor, 0, 5);
        SearchDialog *dialog = searchDialog(mw);
        dialog->showTab(1);
        dialog->setSearchText(QStringLiteral("beta"));
        dialog->setReplaceText(QStringLiteral("X"));
        emit dialog->replaceOne();  // "alpha" is not a match: only finds "beta"
        QCOMPARE(editor->toPlainText(), QStringLiteral("alpha beta"));
        QCOMPARE(editor->selectionRange(), Range(6, 10));
        emit dialog->replaceOne();
        QCOMPARE(editor->toPlainText(), QStringLiteral("alpha X"));
    }
    void replaceExpandsRegexGroups()
    {
        MainWindow mw;
        mw.show();
        Editor *editor = mw.currentEditor();
        SearchDialog *dialog = searchDialog(mw);
        dialog->showTab(1);
        QVERIFY(useRegex(dialog));
        dialog->setSearchText(QStringLiteral("(\\w+)=(\\w+)"));
        for (const QString &with : {QStringLiteral("\\2=\\1"), QStringLiteral("$2=$1")}) {
            setEditorText(editor, QStringLiteral("key=value"));
            selectRange(editor, 0, 9);
            dialog->setReplaceText(with);
            emit dialog->replaceOne();
            QVERIFY2(editor->toPlainText() == QStringLiteral("value=key"), qPrintable(editor->toPlainText()));
        }
    }
    // A matching selection is replaced, then the next match is selected.
    void replaceThenMovesToTheNextMatch()
    {
        MainWindow mw;
        mw.show();
        Editor *editor = mw.currentEditor();
        setEditorText(editor, QStringLiteral("a A a"));
        moveTo(editor, 0);
        SearchDialog *dialog = searchDialog(mw);
        dialog->showTab(1);
        dialog->setSearchText(QStringLiteral("a"));
        dialog->setReplaceText(QStringLiteral("b"));
        emit dialog->replaceOne();  // empty selection: finds the first "a"
        QCOMPARE(editor->toPlainText(), QStringLiteral("a A a"));
        QCOMPARE(editor->selectionRange(), Range(0, 1));
        emit dialog->replaceOne();
        QCOMPARE(editor->toPlainText(), QStringLiteral("b A a"));
        QCOMPARE(editor->selectionRange(), Range(2, 3));
        QVERIFY(setOption(dialog, QStringLiteral("Match &case"), true));
        emit dialog->replaceOne();  // "A" no longer matches
        QCOMPARE(editor->toPlainText(), QStringLiteral("b A a"));
        QCOMPARE(editor->selectionRange(), Range(4, 5));
    }

    // ---- bug 5: an invalid regex is reported and nothing happens ----------
    void invalidRegexIsReportedByEverySearchAction()
    {
        MainWindow mw;
        mw.show();
        Editor *editor = mw.currentEditor();
        setEditorText(editor, QStringLiteral("a(b a(b"));
        selectRange(editor, 1, 2);
        SearchDialog *dialog = searchDialog(mw);
        QVERIFY(useRegex(dialog));
        dialog->setSearchText(QStringLiteral("a(b"));
        dialog->setReplaceText(QStringLiteral("X"));
        const QList<QPair<const char *, std::function<void()>>> actions = {
            {"Find Next", [dialog]() { emit dialog->findNext(); }},
            {"Find Previous", [dialog]() { emit dialog->findPrevious(); }},
            {"Count", [dialog]() { emit dialog->countRequested(); }},
            {"Replace", [dialog]() { emit dialog->replaceOne(); }},
            {"Replace All", [dialog]() { emit dialog->replaceAll(); }},
            {"Replace All in All Opened", [dialog]() { emit dialog->replaceAllInAllOpen(); }},
            {"Find All in Current", [dialog]() { emit dialog->findAllInCurrent(); }},
            {"Find All in All Open", [dialog]() { emit dialog->findAllInAllOpen(); }},
            {"Find in Files", [dialog]() { emit dialog->findInFiles(); }},
            {"Mark All", [dialog]() { emit dialog->markAll(); }},
        };
        for (const auto &action : actions) {
            mw.statusBar()->clearMessage();
            const QString box = messageBoxFrom(action.second);
            QVERIFY2(box.isEmpty(), qPrintable(QString::fromLatin1(action.first) + ": " + box));
            const QString status = mw.statusBar()->currentMessage();
            QVERIFY2(status.contains(QStringLiteral("Invalid regular expression")),
                     qPrintable(QString::fromLatin1(action.first) + ": \"" + status + "\""));
            QCOMPARE(editor->toPlainText(), QStringLiteral("a(b a(b"));
            QCOMPARE(editor->selectionRange(), Range(1, 2));
            QCOMPARE(editor->markCount(), 0);
        }
        bool shownInDialog = false;
        for (QLabel *label : dialog->findChildren<QLabel *>())
            shownInDialog |= label->text().contains(QStringLiteral("Invalid regular expression"));
        QVERIFY(shownInDialog);
        QCOMPARE(mw.statusBar()->currentMessage(),
                 QStringLiteral("Invalid regular expression: missing closing parenthesis at position 3"));
    }
};

PRIMEEDIT_REGRESSION_MAIN(TestB1FindReplace)
#include "test_b1_find_replace.moc"
