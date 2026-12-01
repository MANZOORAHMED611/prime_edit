// Batch B2 regressions (QA on 1.1.1): Replace All keeps bookmarks, folds and
// the caret; Find All results name their Document, cover both panes and
// activate the right tab; the Mark tab's "Bookmark line" option bookmarks the
// matching lines; Undo after Remove Unmarked Lines keeps the bookmarks of the
// lines that survived.
#include "support.h"

#include "core/document.h"
#include "core/searchengine.h"
#include "editor_driver.h"
#include "ui/editor.h"
#include "ui/mainwindow.h"
#include "ui/searchdialog.h"
#include "ui/searchresultspanel.h"

#include <QAction>
#include <QCheckBox>
#include <QDir>
#include <QElapsedTimer>
#include <QRadioButton>
#include <QScopeGuard>
#include <QStandardItemModel>
#include <QTreeView>

namespace {

sptr_t sci(Editor *editor, unsigned int message, uptr_t w = 0, sptr_t l = 0)
{
    return static_cast<ScintillaEditBase *>(editor)->send(message, w, l);
}

// The Find dialog, created the way Search > Find creates it.
SearchDialog *searchDialog(MainWindow &mw)
{
    QMetaObject::invokeMethod(&mw, "find", Qt::DirectConnection);
    return mw.findChild<SearchDialog *>();
}

bool trigger(MainWindow &mw, const QString &text)
{
    for (QAction *action : mw.findChildren<QAction *>()) {
        if (action->text() == text) {
            action->trigger();
            return true;
        }
    }
    return false;
}

QString numberedLines(int count, const QString &word)
{
    QStringList lines;
    for (int i = 1; i <= count; ++i)
        lines << QStringLiteral("line %1 %2 end").arg(i).arg(word);
    return lines.join(QLatin1Char('\n')) + QLatin1Char('\n');
}

QString bookmarkText(const QSet<int> &set)
{
    QList<int> sorted = set.values();
    std::sort(sorted.begin(), sorted.end());
    QStringList parts;
    for (int line : sorted)
        parts << QString::number(line);
    return QStringLiteral("[%1]").arg(parts.join(QLatin1Char(',')));
}

QStandardItemModel *resultsModel(MainWindow &mw)
{
    auto *panel = mw.findChild<SearchResultsPanel *>();
    auto *view = panel ? panel->findChild<QTreeView *>() : nullptr;
    return view ? qobject_cast<QStandardItemModel *>(view->model()) : nullptr;
}

QStringList resultGroups(MainWindow &mw)
{
    QStringList groups;
    QStandardItemModel *model = resultsModel(mw);
    for (int row = 0; model && row < model->rowCount(); ++row)
        groups << model->item(row)->text();
    return groups;
}

// Double-clicks the first result of the group labelled `group`.
bool activateFirstResult(MainWindow &mw, const QString &group)
{
    QStandardItemModel *model = resultsModel(mw);
    auto *view = mw.findChild<SearchResultsPanel *>()->findChild<QTreeView *>();
    for (int row = 0; model && row < model->rowCount(); ++row) {
        QStandardItem *item = model->item(row);
        if (item->text() == group && item->rowCount() > 0) {
            emit view->doubleClicked(item->child(0)->index());
            return true;
        }
    }
    return false;
}

// Sets the Find dialog's case, whole-word and mode controls.
void setDialogOptions(SearchDialog *dialog, const SearchEngine::Options &options)
{
    const QStringList modes = {QStringLiteral("&Normal"),
                               QStringLiteral("&Extended (\\n, \\r, \\t, \\0, \\x...)"),
                               QStringLiteral("Regular &expression")};
    for (QCheckBox *box : dialog->findChildren<QCheckBox *>()) {
        if (box->text() == QStringLiteral("Match &case"))
            box->setChecked(options.caseSensitive);
        if (box->text() == QStringLiteral("Match &whole word only"))
            box->setChecked(options.wholeWord);
    }
    for (QRadioButton *radio : dialog->findChildren<QRadioButton *>()) {
        if (radio->text() == modes.value(int(options.mode)))
            radio->setChecked(true);
    }
}

QString writeFile(const regression::TempDir &tmp, const QString &name, const QByteArray &bytes)
{
    const QString path = tmp.filePath(name);
    QDir().mkpath(QFileInfo(path).absolutePath());
    return regression::writeBytes(path, bytes) ? path : QString();
}

} // namespace

class TestB2ReplaceFindAll : public QObject
{
    Q_OBJECT

private slots:
    // ---- bug 1: Replace All edits only the matched ranges -----------------
    void replaceAllKeepsBookmarks()
    {
        MainWindow mw;
        mw.show();
        Editor *editor = mw.currentEditor();
        const QString original = numberedLines(200, QStringLiteral("foo"));
        setEditorText(editor, original);
        editor->setBookmarks({3, 7, 150});
        SearchDialog *dialog = searchDialog(mw);
        dialog->setSearchText(QStringLiteral("foo"));
        dialog->setReplaceText(QStringLiteral("barbaz"));
        emit dialog->replaceAll();
        QCOMPARE(editor->toPlainText(), numberedLines(200, QStringLiteral("barbaz")));
        QCOMPARE(bookmarkText(editor->bookmarks()), QStringLiteral("[3,7,150]"));
        undo(editor);  // one undo step restores everything
        QCOMPARE(editor->toPlainText(), original);
        QVERIFY(!sci(editor, SCI_CANUNDO));
        QCOMPARE(bookmarkText(editor->bookmarks()), QStringLiteral("[3,7,150]"));
    }

    // Every match is outside the folded body. An edit inside hidden text
    // still reveals it (SC_AUTOMATICFOLD_SHOW, the editor's D2 rule).
    void replaceAllKeepsFoldsCaretAndScroll()
    {
        regression::TempDir tmp;
        const QString path = writeFile(tmp, QStringLiteral("fold.cpp"),
                                       QByteArray("int x = 1;\nvoid f() {\n  y = 2;\n  y = 3;\n}\n")
                                           + numberedLines(80, QStringLiteral("x")).toUtf8());
        MainWindow mw;
        mw.show();
        Editor *editor = mw.openFile(path);
        QVERIFY(editor);
        editor->foldAll();
        QCOMPARE(editor->foldedRegions(), QList<int>{1});
        QVERIFY(!editor->isLineVisible(3));
        editor->goToLineColumn(60, 1);
        sci(editor, SCI_SETFIRSTVISIBLELINE, 40);
        const sptr_t firstVisible = sci(editor, SCI_GETFIRSTVISIBLELINE);
        SearchDialog *dialog = searchDialog(mw);
        dialog->setSearchText(QStringLiteral("x"));
        dialog->setReplaceText(QStringLiteral("value"));
        emit dialog->replaceAll();
        QVERIFY(editor->toPlainText().startsWith(QStringLiteral("int value = 1;\nvoid f() {\n  y = 2;")));
        QCOMPARE(editor->foldedRegions(), QList<int>{1});
        QVERIFY2(!editor->isLineVisible(3), "the folded body was unfolded");
        QCOMPARE(editor->currentLine(), 60);
        QCOMPARE(editor->currentColumn(), 1);
        QCOMPARE(sci(editor, SCI_GETFIRSTVISIBLELINE), firstVisible);
    }

    void replaceAllInAllOpenedKeepsBookmarks()
    {
        regression::TempDir tmp;
        const QString path = writeFile(tmp, QStringLiteral("other.txt"),
                                       numberedLines(20, QStringLiteral("foo")).toUtf8());
        MainWindow mw;
        mw.show();
        Editor *first = mw.currentEditor();
        setEditorText(first, numberedLines(10, QStringLiteral("foo")));
        first->setBookmarks({2, 9});
        Editor *second = mw.openFile(path);
        QVERIFY(second && second != first);
        second->setBookmarks({1, 15, 20});
        SearchDialog *dialog = searchDialog(mw);
        dialog->setSearchText(QStringLiteral("foo"));
        dialog->setReplaceText(QStringLiteral("b"));
        emit dialog->replaceAllInAllOpen();
        QCOMPARE(first->toPlainText(), numberedLines(10, QStringLiteral("b")));
        QCOMPARE(second->toPlainText(), numberedLines(20, QStringLiteral("b")));
        QCOMPARE(bookmarkText(first->bookmarks()), QStringLiteral("[2,9]"));
        QCOMPARE(bookmarkText(second->bookmarks()), QStringLiteral("[1,15,20]"));
    }

    // The match-by-match path gives exactly the text the old whole-text
    // replace gave, for every mode, backreferences and empty matches included.
    void replaceAllMatchesWholeTextReplace_data()
    {
        QTest::addColumn<int>("mode");
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("pattern");
        QTest::addColumn<QString>("replacement");
        QTest::addColumn<bool>("caseSensitive");
        QTest::addColumn<bool>("wholeWord");
        const QString arabic = QStringLiteral("مرحبا ab مرحبا\nAB 😀ab\r\nab");
        QTest::newRow("normal") << int(SearchEngine::Normal) << arabic << "ab" << "XYZ" << false << false;
        QTest::newRow("normal-case") << int(SearchEngine::Normal) << arabic << "ab" << "" << true << false;
        QTest::newRow("whole-word") << int(SearchEngine::Normal) << "ab abc ab" << "ab" << "q" << false << true;
        QTest::newRow("extended") << int(SearchEngine::Extended) << "a\tb\na\tb" << "\\t" << "\\n" << false << false;
        QTest::newRow("regex-backref") << int(SearchEngine::Regex) << "ab ab cd" << "(a)(b)" << "\\2\\1\\0\\9" << false << false;
        QTest::newRow("regex-empty-match") << int(SearchEngine::Regex) << "abc" << "x*" << "-" << false << false;
        QTest::newRow("regex-anchors") << int(SearchEngine::Regex) << "ab\nab" << "^a|b$" << "<>" << false << false;
        QTest::newRow("regex-astral") << int(SearchEngine::Regex) << "😀a😀" << "." << "[$&]" << false << false;
    }
    void replaceAllMatchesWholeTextReplace()
    {
        QFETCH(int, mode);
        QFETCH(QString, text);
        QFETCH(QString, pattern);
        QFETCH(QString, replacement);
        QFETCH(bool, caseSensitive);
        QFETCH(bool, wholeWord);
        SearchEngine::Options options;
        options.mode = SearchEngine::Mode(mode);
        options.caseSensitive = caseSensitive;
        options.wholeWord = wholeWord;
        SearchEngine engine;
        const QString expected = engine.replaceInText(text, pattern, replacement, options);

        MainWindow mw;
        mw.show();
        Editor *editor = mw.currentEditor();
        setEditorText(editor, text);
        SearchDialog *dialog = searchDialog(mw);
        dialog->setSearchText(pattern);
        dialog->setReplaceText(replacement);
        setDialogOptions(dialog, options);
        QCOMPARE(int(dialog->searchOptions().mode), mode);
        QCOMPARE(dialog->searchOptions().caseSensitive, caseSensitive);
        QCOMPARE(dialog->searchOptions().wholeWord, wholeWord);
        emit dialog->replaceAll();
        QCOMPARE(editor->toPlainText(), expected);
    }

    // Opt-in timing (PRIMEEDIT_B2_BENCH=1): 100k replacements in ~20 MB.
    void replaceAllLargeFileTiming()
    {
        if (qEnvironmentVariableIsEmpty("PRIMEEDIT_B2_BENCH"))
            QSKIP("set PRIMEEDIT_B2_BENCH=1 to time Replace All on a 20 MB buffer");
        QString text;
        const QString filler(190, QLatin1Char('.'));
        for (int i = 0; i < 100000; ++i)
            text += QStringLiteral("foo ") + filler + QLatin1Char('\n');
        MainWindow mw;
        mw.show();
        Editor *editor = mw.currentEditor();
        setEditorText(editor, text);
        editor->setBookmarks({10, 50000, 99999});
        SearchDialog *dialog = searchDialog(mw);
        dialog->setSearchText(QStringLiteral("foo"));
        dialog->setReplaceText(QStringLiteral("quux"));
        QElapsedTimer timer;
        timer.start();
        emit dialog->replaceAll();
        qInfo("Replace All: 100000 replacements in %lld bytes took %lld ms",
              qint64(text.size()), timer.elapsed());
        QVERIFY(editor->toPlainText().startsWith(QStringLiteral("quux ")));
        QCOMPARE(int(sci(editor, SCI_GETLENGTH)), text.size() + 100000);
    }

    // ---- bug 2: Find All in All Opened Documents --------------------------
    void findAllInAllOpenIdentifiesDocumentsInBothPanes()
    {
        regression::TempDir tmp;
        const QString aPath = writeFile(tmp, QStringLiteral("a/same.txt"), "alpha\nneedle a\n");
        const QString decoy = writeFile(tmp, QStringLiteral("b/same.txt"), "needle decoy\n");
        const QString cPath = writeFile(tmp, QStringLiteral("c.txt"), "1\n2\nneedle c\n");
        QVERIFY(!aPath.isEmpty() && !decoy.isEmpty() && !cPath.isEmpty());
        const QString oldCwd = QDir::currentPath();
        QDir::setCurrent(QFileInfo(decoy).absolutePath());
        auto restore = qScopeGuard([&oldCwd] { QDir::setCurrent(oldCwd); });

        MainWindow mw;
        mw.show();
        Editor *untitled = mw.currentEditor();
        setEditorText(untitled, QStringLiteral("x\ny\nz\nneedle untitled\n"));
        Editor *a = mw.openFile(aPath);
        QVERIFY(a);
        a->setCursorPosition(a->textLength());
        typeText(a, QStringLiteral("tail"));  // modified: the tab reads "same.txt *"
        QVERIFY(a->document()->isModified());
        Editor *c = mw.openFile(cPath);
        QVERIFY(c);
        QVERIFY(trigger(mw, QStringLiteral("&Move to Other View")));
        QVERIFY(mw.isSplit());
        const int editorCount = mw.allEditors().size();

        SearchDialog *dialog = searchDialog(mw);
        dialog->setSearchText(QStringLiteral("needle"));
        emit dialog->findAllInAllOpen();
        const QStringList groups = resultGroups(mw);
        QVERIFY2(groups.size() == 3, qPrintable(groups.join(QLatin1String(" | "))));
        QVERIFY2(groups.contains(aPath), qPrintable(groups.join(QLatin1String(" | "))));
        QVERIFY2(groups.contains(cPath), qPrintable(groups.join(QLatin1String(" | "))));
        QVERIFY(groups.contains(untitled->document()->displayName()));

        QVERIFY(activateFirstResult(mw, aPath));
        QCOMPARE(mw.allEditors().size(), editorCount);  // nothing opened from disk
        QCOMPARE(mw.currentEditor(), a);
        QCOMPARE(a->currentLine(), 2);

        QVERIFY(activateFirstResult(mw, cPath));
        QCOMPARE(mw.currentEditor(), c);
        QCOMPARE(c->currentLine(), 3);

        QVERIFY(activateFirstResult(mw, untitled->document()->displayName()));
        QCOMPARE(mw.currentEditor(), untitled);
        QCOMPARE(untitled->currentLine(), 4);
        QCOMPARE(mw.allEditors().size(), editorCount);
    }

    // ---- bug 3: Find All in Current Document ------------------------------
    void findAllInCurrentJumpsToItsOwnDocument()
    {
        regression::TempDir tmp;
        const QString one = writeFile(tmp, QStringLiteral("fa1.txt"), "1\n2\nhit\n4\n5\nhit\n");
        const QString two = writeFile(tmp, QStringLiteral("fa2.txt"), "a\nb\nc\nd\ne\nf\ng\nh\n");
        MainWindow mw;
        mw.show();
        Editor *first = mw.openFile(one);
        Editor *second = mw.openFile(two);
        QVERIFY(first && second);
        mw.openFile(one);  // back to fa1.txt
        QCOMPARE(mw.currentEditor(), first);
        SearchDialog *dialog = searchDialog(mw);
        dialog->setSearchText(QStringLiteral("hit"));
        emit dialog->findAllInCurrent();
        QCOMPARE(resultGroups(mw), QStringList{one});

        mw.openFile(two);
        QCOMPARE(mw.currentEditor(), second);
        second->goToLine(1);
        QStandardItemModel *model = resultsModel(mw);
        auto *view = mw.findChild<SearchResultsPanel *>()->findChild<QTreeView *>();
        emit view->doubleClicked(model->item(0)->child(1)->index());  // line 6 of fa1.txt
        QCOMPARE(mw.currentEditor(), first);
        QCOMPARE(first->currentLine(), 6);
        QCOMPARE(second->currentLine(), 1);
    }

    // ---- bug 4: Mark tab, Bookmark line -----------------------------------
    void markAllBookmarksMatchingLines()
    {
        MainWindow mw;
        mw.show();
        Editor *editor = mw.currentEditor();
        setEditorText(editor, QStringLiteral("a hit\nb\nhit hit\nc\nd\nend hit"));
        editor->setBookmarks({4});
        SearchDialog *dialog = searchDialog(mw);
        dialog->showTab(3);
        dialog->setSearchText(QStringLiteral("hit"));
        QCheckBox *box = nullptr;
        for (QCheckBox *candidate : dialog->findChildren<QCheckBox *>()) {
            if (candidate->text() == QStringLiteral("Bookmark line"))
                box = candidate;
        }
        QVERIFY(box);
        emit dialog->markAll();
        QCOMPARE(editor->markCount(), 4);
        QCOMPARE(bookmarkText(editor->bookmarks()), QStringLiteral("[4]"));  // unticked: no bookmarks
        box->setChecked(true);
        emit dialog->markAll();
        QCOMPARE(editor->markCount(), 4);
        QCOMPARE(bookmarkText(editor->bookmarks()), QStringLiteral("[1,3,4,6]"));
    }

    // ---- bug 5: Undo after Remove Unmarked Lines --------------------------
    void undoAfterRemoveUnmarkedKeepsBookmarks()
    {
        MainWindow mw;
        mw.show();
        Editor *editor = mw.currentEditor();
        setEditorText(editor, QStringLiteral("l1\nl2\nl3\nl4\nl5"));
        editor->setBookmarks({2, 4});
        QVERIFY(trigger(mw, QStringLiteral("Remove Unmarked Lines")));
        QCOMPARE(editor->toPlainText(), QStringLiteral("l2\nl4"));
        QCOMPARE(bookmarkText(editor->bookmarks()), QStringLiteral("[1,2]"));
        undo(editor);
        QCOMPARE(editor->toPlainText(), QStringLiteral("l1\nl2\nl3\nl4\nl5"));
        QCOMPARE(bookmarkText(editor->bookmarks()), QStringLiteral("[2,4]"));
        QVERIFY(trigger(mw, QStringLiteral("Inverse Bookmark")));
        QCOMPARE(bookmarkText(editor->bookmarks()), QStringLiteral("[1,3,5]"));
        QVERIFY(trigger(mw, QStringLiteral("Cut Bookmarked Lines")));
        QCOMPARE(editor->toPlainText(), QStringLiteral("l2\nl4"));
    }

    // The same text results keepLines gave, trailing EOL rules included.
    void removeLinesKeepsTextRules_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QList<int>>("marks");
        QTest::addColumn<bool>("unmarked");
        QTest::addColumn<QString>("expected");
        QTest::newRow("trailing-eol") << "a\nb\nc\n" << QList<int>{2} << true << "b\n";
        QTest::newRow("all-removed-keeps-eol") << "a\nb\n" << QList<int>{} << true << "\n";
        QTest::newRow("last-line") << "a\nb\nc" << QList<int>{3} << false << "a\nb";
        QTest::newRow("first-run") << "a\nb\nc" << QList<int>{1, 2} << false << "c";
        QTest::newRow("crlf") << "a\r\nb\r\nc\r\n" << QList<int>{1, 3} << true << "a\r\nc\r\n";
        QTest::newRow("all-marked") << "a\nb" << QList<int>{1, 2} << false << "";
    }
    void removeLinesKeepsTextRules()
    {
        QFETCH(QString, text);
        QFETCH(QList<int>, marks);
        QFETCH(bool, unmarked);
        QFETCH(QString, expected);
        MainWindow mw;
        mw.show();
        Editor *editor = mw.currentEditor();
        setEditorText(editor, text);
        editor->setBookmarks(QSet<int>(marks.begin(), marks.end()));
        QVERIFY(trigger(mw, unmarked ? QStringLiteral("Remove Unmarked Lines")
                                     : QStringLiteral("Remove Bookmarked Lines")));
        QCOMPARE(editor->toPlainText(), expected);
        undo(editor);
        QCOMPARE(editor->toPlainText(), text);
    }
};

PRIMEEDIT_REGRESSION_MAIN(TestB2ReplaceFindAll)
#include "test_b2_replace_find_all.moc"
