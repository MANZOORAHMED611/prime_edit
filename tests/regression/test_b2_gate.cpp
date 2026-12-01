// B2 output gate, round 1 (Umar): Replace All must stay linear when many
// matches share one long line, and Undo after Remove Unmarked Lines must put
// every surviving bookmark back on its line, empty lines and a buffer emptied
// to one line included.
#include "support.h"

#include "core/searchengine.h"
#include "core/texttransforms.h"
#include "editor_driver.h"
#include "ui/editor.h"
#include "ui/mainwindow.h"
#include "ui/searchdialog.h"

#include <QAction>
#include <QElapsedTimer>
#include <QRandomGenerator>

namespace {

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

QString bookmarkText(const QSet<int> &set)
{
    QList<int> sorted = set.values();
    std::sort(sorted.begin(), sorted.end());
    QStringList parts;
    for (int line : sorted)
        parts << QString::number(line);
    return QStringLiteral("[%1]").arg(parts.join(QLatin1Char(',')));
}

// Replace All of `pattern` with `with` through the Find dialog; returns ms.
qint64 timedReplaceAll(MainWindow &mw, const QString &pattern, const QString &with)
{
    SearchDialog *dialog = searchDialog(mw);
    dialog->setSearchText(pattern);
    dialog->setReplaceText(with);
    QElapsedTimer timer;
    timer.start();
    emit dialog->replaceAll();
    return timer.elapsed();
}

struct RemoveCase {
    QString text;
    QSet<int> marks;  // 1-based, as set
    bool unmarked = true;
};

// One Remove Bookmarked/Unmarked Lines + Undo + Redo, checked against
// keepLines and the expected bookmarks. Empty when everything matched.
QString checkRemove(MainWindow &mw, Editor *editor, const RemoveCase &c)
{
    setEditorText(editor, c.text);
    editor->setBookmarks(c.marks);
    const QSet<int> before = editor->bookmarks();
    QSet<int> zero;
    for (int line : before)
        zero.insert(line - 1);
    const QString expected = TextTransforms::keepLines(c.text, zero, c.unmarked);
    trigger(mw, c.unmarked ? QStringLiteral("Remove Unmarked Lines") : QStringLiteral("Remove Bookmarked Lines"));
    const QString after = editor->rawText();
    const int real = int(TextTransforms::splitLines(c.text).lines.size());
    QSet<int> wantMarks;
    for (int i = 0, k = 0; c.unmarked && i < real; ++i) {
        if (zero.contains(i))
            wantMarks.insert(++k);
    }
    QString shown = c.text;
    shown.replace(QLatin1Char('\r'), QLatin1String("\\r")).replace(QLatin1Char('\n'), QLatin1String("\\n"));
    const QString where = QLatin1String(" text=\"") + shown + QLatin1String("\" marks=") + bookmarkText(before)
                          + (c.unmarked ? QLatin1String(" unmarked") : QLatin1String(" bookmarked"));
    if (after != expected)
        return QStringLiteral("text") + where;
    if (editor->bookmarks() != wantMarks)
        return QStringLiteral("marks %1 want %2").arg(bookmarkText(editor->bookmarks()), bookmarkText(wantMarks)) + where;
    if (after == c.text)
        return QString();
    undo(editor);
    if (editor->rawText() != c.text)
        return QStringLiteral("undo text") + where;
    if (c.unmarked && editor->bookmarks() != before)
        return QStringLiteral("undo marks %1").arg(bookmarkText(editor->bookmarks())) + where;
    redo(editor);
    return editor->rawText() == after ? QString() : QStringLiteral("redo text") + where;
}

} // namespace

class TestB2Gate : public QObject
{
    Q_OBJECT

private slots:
    // B1: byte positions were found per match by walking from the line start,
    // O(matches x line length). 40k matches on one 80 KB line took ~26 s.
    void replaceAllManyMatchesOnOneLine()
    {
        MainWindow mw;
        mw.show();
        Editor *editor = mw.currentEditor();
        setEditorText(editor, QStringLiteral("ab").repeated(40000) + QStringLiteral("\n"));
        const qint64 ms = timedReplaceAll(mw, QStringLiteral("a"), QStringLiteral("x"));
        qInfo("Replace All: 40000 matches on one 80000-character line took %lld ms", ms);
        QCOMPARE(editor->toPlainText(), QStringLiteral("xb").repeated(40000) + QStringLiteral("\n"));
#ifdef PRIMEEDIT_TIMING_ASSERTS
        QVERIFY2(ms < 1000, qPrintable(QStringLiteral("%1 ms").arg(ms)));
#endif
    }

    // Non-ASCII before and between matches on the long line: the running
    // byte count must follow UTF-8 widths (2, 3 and 4 bytes).
    void replaceAllOneLineMixedWidths()
    {
        MainWindow mw;
        mw.show();
        Editor *editor = mw.currentEditor();
        const QString unit = QStringLiteral("مa中😀");
        setEditorText(editor, QStringLiteral("é") + unit.repeated(5000));
        timedReplaceAll(mw, QStringLiteral("a"), QStringLiteral("ZZ"));
        QCOMPARE(editor->toPlainText(), QStringLiteral("é") + QStringLiteral("مZZ中😀").repeated(5000));
    }

    // Opt-in (PRIMEEDIT_B2_BENCH=1): 1M tiny matches on short lines.
    void replaceAllMillionShortLines()
    {
        if (qEnvironmentVariableIsEmpty("PRIMEEDIT_B2_BENCH"))
            QSKIP("set PRIMEEDIT_B2_BENCH=1 to time 1M matches on short lines");
        MainWindow mw;
        mw.show();
        Editor *editor = mw.currentEditor();
        setEditorText(editor, QStringLiteral("a\n").repeated(1000000));
        const qint64 ms = timedReplaceAll(mw, QStringLiteral("a"), QStringLiteral("bb"));
        qInfo("Replace All: 1000000 matches on 1000000 short lines took %lld ms", ms);
        QCOMPARE(editor->textLength(), 3000000);
    }

    // M1 (a): the kept empty line before a removed last line kept its
    // bookmark, but Undo moved it down a line ([1,3] instead of [1,2]).
    void undoRemoveUnmarkedEmptyLineBeforeLast()
    {
        MainWindow mw;
        mw.show();
        Editor *editor = mw.currentEditor();
        setEditorText(editor, QStringLiteral("x\n\nlast"));
        editor->setBookmarks({1, 2});
        QVERIFY(trigger(mw, QStringLiteral("Remove Unmarked Lines")));
        QCOMPARE(editor->toPlainText(), QStringLiteral("x\n"));
        QCOMPARE(bookmarkText(editor->bookmarks()), QStringLiteral("[1,2]"));
        undo(editor);
        QCOMPARE(editor->toPlainText(), QStringLiteral("x\n\nlast"));
        QCOMPARE(bookmarkText(editor->bookmarks()), QStringLiteral("[1,2]"));
    }

    // M1 (b): only a bookmarked empty first line is kept. Deleting the whole
    // buffer reset Scintilla's line data, so the bookmark was lost both after
    // the removal and after Undo.
    void undoRemoveUnmarkedKeepsOnlyEmptyLine()
    {
        MainWindow mw;
        mw.show();
        Editor *editor = mw.currentEditor();
        setEditorText(editor, QStringLiteral("\nabc"));
        editor->setBookmarks({1});
        QVERIFY(trigger(mw, QStringLiteral("Remove Unmarked Lines")));
        QCOMPARE(editor->toPlainText(), QString());
        QCOMPARE(bookmarkText(editor->bookmarks()), QStringLiteral("[1]"));
        undo(editor);
        QCOMPARE(editor->toPlainText(), QStringLiteral("\nabc"));
        QCOMPARE(bookmarkText(editor->bookmarks()), QStringLiteral("[1]"));
    }

    // Umar's fuzz: 500 random documents (LF or CRLF, empty lines, non-ASCII,
    // with and without a trailing EOL) through Remove + Undo + Redo.
    void removeLinesFuzz()
    {
        QRandomGenerator rng(99);
        MainWindow mw;
        mw.show();
        Editor *editor = mw.currentEditor();
        static const QStringList atoms = {"a", "b", "", "😀م", "xyz"};
        QStringList failures;
        for (int t = 0; t < 500; ++t) {
            const QString eol = rng.bounded(3) == 0 ? QStringLiteral("\r\n") : QStringLiteral("\n");
            QStringList lines;
            for (int i = rng.bounded(0, 7); i > 0; --i)
                lines << atoms.at(rng.bounded(int(atoms.size())));
            RemoveCase c;
            c.text = lines.join(eol) + (rng.bounded(2) ? eol : QString());
            const int real = int(TextTransforms::splitLines(c.text).lines.size());
            for (int line = 1; line <= real; ++line) {
                if (rng.bounded(2))
                    c.marks.insert(line);
            }
            c.unmarked = rng.bounded(2);
            const QString failure = checkRemove(mw, editor, c);
            if (!failure.isEmpty())
                failures << failure;
        }
        QVERIFY2(failures.isEmpty(), qPrintable(QStringLiteral("%1 of 500: %2")
                                                    .arg(failures.size())
                                                    .arg(failures.mid(0, 5).join(QLatin1String(" | ")))));
    }
};

PRIMEEDIT_REGRESSION_MAIN(TestB2Gate)
#include "test_b2_gate.moc"
