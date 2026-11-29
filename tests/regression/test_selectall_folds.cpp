// SB6 regression: Select All keeps every fold collapsed, as 1.0.2 and
// Notepad++ do. The selection spans the hidden text; nothing is revealed.
// The D2 rule that a caret entering hidden text reveals it still holds.
#include "support.h"

#include "core/document.h"
#include "editor_driver.h"
#include "ui/editor.h"
#include "ui/mainwindow.h"

#include <QAction>
#include <QApplication>

namespace {

// Two top-level folds; the file ends inside the second fold's last line, so
// a whole-document selection's caret sits on a hidden line.
const QString kSource = QStringLiteral("int a() {\n  a();\n}\nint b() {\n  b();\n}");
const QList<int> kHeaders = {0, 3};
const QList<int> kBodyLines = {2, 3, 5, 6};  // 1-based, hidden when folded

sptr_t sci(Editor *editor, unsigned int message)
{
    return static_cast<ScintillaEditBase *>(editor)->send(message);
}

// Lets SCN_UPDATEUI arrive, as it does after a real repaint.
void settle(Editor *editor)
{
    editor->viewport()->repaint();
    QApplication::processEvents();
}

QString foldState(Editor *editor)
{
    QStringList hidden;
    for (int line : kBodyLines) {
        if (!editor->isLineVisible(line))
            hidden << QString::number(line);
    }
    return QStringLiteral("folded=%1 hidden=[%2]")
        .arg(editor->foldedRegions().size())
        .arg(hidden.join(QLatin1Char(',')));
}

void verifyFoldsKeptAndAllSelected(Editor *editor)
{
    settle(editor);
    QCOMPARE(sci(editor, SCI_GETSELECTIONSTART), sptr_t(0));
    QCOMPARE(sci(editor, SCI_GETSELECTIONEND), sci(editor, SCI_GETLENGTH));
    QVERIFY2(editor->foldedRegions() == kHeaders, qPrintable(foldState(editor)));
    for (int line : kBodyLines)
        QVERIFY2(!editor->isLineVisible(line), qPrintable(foldState(editor)));
}

void bindSource(Document &doc)
{
    doc.setText(kSource);
    doc.setLanguage(QStringLiteral("cpp"));
    doc.setModified(false);
}

QAction *selectAllAction(MainWindow &window)
{
    for (QAction *action : window.findChildren<QAction *>()) {
        if (action->shortcut() == QKeySequence(QKeySequence::SelectAll))
            return action;
    }
    return nullptr;
}

} // namespace

class TestSelectAllFolds : public QObject
{
    Q_OBJECT

private slots:
    void editorSelectAllKeepsFolds()
    {
        Document doc;
        bindSource(doc);
        Editor editor(&doc);
        editor.show();
        editor.foldAll();
        settle(&editor);
        QCOMPARE(editor.foldedRegions(), kHeaders);

        editor.selectAll();
        verifyFoldsKeptAndAllSelected(&editor);
    }

    void ctrlAKeystrokeKeepsFolds()
    {
        Document doc;
        bindSource(doc);
        Editor editor(&doc);
        editor.show();
        editor.foldAll();
        settle(&editor);

        keyChord(&editor, Qt::Key_A, Qt::ControlModifier);
        verifyFoldsKeptAndAllSelected(&editor);
    }

    void menuSelectAllKeepsFolds()
    {
        regression::TempDir tmp;
        QVERIFY(tmp.isValid());
        const QString path = tmp.filePath(QStringLiteral("folds.cpp"));
        QVERIFY(regression::writeBytes(path, kSource.toUtf8()));
        MainWindow window;
        window.show();
        Editor *editor = window.openFile(path);
        QVERIFY(editor);
        editor->foldAll();
        settle(editor);
        QCOMPARE(editor->foldedRegions(), kHeaders);

        QAction *action = selectAllAction(window);
        QVERIFY(action);
        action->trigger();
        verifyFoldsKeptAndAllSelected(editor);
    }

    // D2 still holds after Select All: a caret moved into hidden text reveals
    // that fold, and only that one.
    void caretEnteringHiddenTextAfterSelectAllReveals()
    {
        Document doc;
        bindSource(doc);
        Editor editor(&doc);
        editor.show();
        editor.foldAll();
        editor.selectAll();
        settle(&editor);

        moveTo(&editor, editor.positionFromLine(2));
        settle(&editor);
        QVERIFY2(editor.isLineVisible(2), qPrintable(foldState(&editor)));
        QCOMPARE(editor.foldedRegions(), QList<int>({3}));
    }

    // A selection that is not the whole document still reveals what it spans.
    void partialSelectionIntoFoldStillReveals()
    {
        Document doc;
        bindSource(doc);
        Editor editor(&doc);
        editor.show();
        editor.foldAll();
        settle(&editor);

        selectRange(&editor, 0, editor.positionFromLine(5));
        settle(&editor);
        QVERIFY2(editor.isLineVisible(2), qPrintable(foldState(&editor)));
        QVERIFY2(editor.isLineVisible(5), qPrintable(foldState(&editor)));
    }
};

PRIMEEDIT_REGRESSION_MAIN(TestSelectAllFolds)

#include "test_selectall_folds.moc"
