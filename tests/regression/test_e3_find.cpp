// Batch E3 (QA pass 2, UI behaviour): the Find dialog's In selection option
// and Find References rows for non-file URIs. Every test drives a real,
// offscreen MainWindow.
#include "support.h"
#include "editor_driver.h"

#include "core/document.h"
#include "core/lspclient.h"
#include "ui/editor.h"
#include "ui/mainwindow.h"
#include "ui/searchdialog.h"
#include "ui/searchresultspanel.h"

#include <QMessageBox>
#include <QStandardItemModel>
#include <QStatusBar>
#include <QTimer>
#include <QTreeView>

#include <Scintilla.h>

namespace {

bool showActive(MainWindow &mw)
{
    mw.resize(1200, 800);
    mw.show();
    mw.activateWindow();
    return QTest::qWaitForWindowActive(&mw);
}

bool invoke(MainWindow &mw, const char *slot)
{
    return QMetaObject::invokeMethod(&mw, slot, Qt::DirectConnection);
}

Editor *openWith(MainWindow &mw, const regression::TempDir &dir, const QString &name, const QByteArray &bytes)
{
    const QString path = dir.filePath(name);
    return regression::writeBytes(path, bytes) ? mw.openFile(path) : nullptr;
}

void selectRectangle(Editor *e, int anchorLine, int anchorCol, int caretLine, int caretCol)
{
    e->send(SCI_SETRECTANGULARSELECTIONANCHOR, e->send(SCI_POSITIONFROMLINE, anchorLine) + anchorCol);
    e->send(SCI_SETRECTANGULARSELECTIONCARET, e->send(SCI_POSITIONFROMLINE, caretLine) + caretCol);
}

// The Find dialog, created hidden so the editor keeps its selection.
SearchDialog *hiddenDialog(MainWindow &mw)
{
    invoke(mw, "find");
    auto *dialog = mw.findChild<SearchDialog *>();
    if (dialog)
        dialog->hide();
    return dialog;
}

QStandardItemModel *resultsModel(MainWindow &mw)
{
    auto *panel = mw.findChild<SearchResultsPanel *>();
    auto *tree = panel ? panel->findChild<QTreeView *>() : nullptr;
    return tree ? qobject_cast<QStandardItemModel *>(tree->model()) : nullptr;
}

// Find All rows under the first (only) group of Search Results.
int findAllRows(MainWindow &mw)
{
    QStandardItemModel *model = resultsModel(mw);
    return model && model->rowCount() > 0 ? model->item(0)->rowCount() : -1;
}

// Accepts every modal QMessageBox and keeps its text (Count's answer).
class BoxReader
{
public:
    BoxReader()
    {
        QObject::connect(&m_timer, &QTimer::timeout, [this]() {
            auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            if (!box)
                return;
            texts << box->text();
            box->accept();
        });
        m_timer.start(20);
    }
    QStringList texts;

private:
    QTimer m_timer;
};

QString countAnswer(SearchDialog *dialog)
{
    BoxReader reader;
    emit dialog->countRequested();
    if (!QTest::qWaitFor([&reader]() { return !reader.texts.isEmpty(); }, 5000))
        return QString();
    return reader.texts.first();
}

} // namespace

class TestE3Find : public QObject
{
    Q_OBJECT

private slots:
    void multiLineSelectionTurnsOnInSelection_data();
    void multiLineSelectionTurnsOnInSelection();
    void oneLineSelectionStillFillsTheSearchText();
    void columnSelectionCountMarkFindAllAgreeWithReplaceAll();
    void streamSelectionFindAllHonoursInSelection();
    void referenceWithNonFileUriShowsTheUriAndDoesNothing();
    void rangesContainMatchesALinearScan();
};

void TestE3Find::multiLineSelectionTurnsOnInSelection_data()
{
    QTest::addColumn<QByteArray>("bytes");
    QTest::addColumn<QByteArray>("slot");
    QTest::newRow("LF, Ctrl+H") << QByteArray("alpha\nbeta\ngamma\n") << QByteArray("replace");
    QTest::newRow("LF, Ctrl+F") << QByteArray("alpha\nbeta\ngamma\n") << QByteArray("find");
    QTest::newRow("CRLF, Ctrl+H") << QByteArray("alpha\r\nbeta\r\ngamma\r\n") << QByteArray("replace");
    QTest::newRow("CR, Ctrl+F") << QByteArray("alpha\rbeta\rgamma\r") << QByteArray("find");
}

// M1: fillSearchFromSelection looked for U+2029, which selectedText() never
// returns, so a multi-line selection replaced the search text instead. As the
// code's comment says (Notepad++), the search text stays as it was.
void TestE3Find::multiLineSelectionTurnsOnInSelection()
{
    QFETCH(QByteArray, bytes);
    QFETCH(QByteArray, slot);
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *e = openWith(mw, dir, "lines.txt", bytes);
    QVERIFY(e);
    SearchDialog *dialog = hiddenDialog(mw);
    QVERIFY(dialog);
    dialog->setSearchText("kept");
    dialog->setInSelection(false);
    selectRange(e, 0, 9);  // "alpha", the line break, "be.."
    QVERIFY(invoke(mw, slot.constData()));
    qInfo() << "inSelection =" << dialog->inSelection() << " searchText =" << dialog->searchText();
    QVERIFY2(dialog->inSelection(), "a multi-line selection did not turn on In selection");
    QCOMPARE(dialog->searchText(), QStringLiteral("kept"));
}

void TestE3Find::oneLineSelectionStillFillsTheSearchText()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *e = openWith(mw, dir, "lines.txt", "alpha\nbeta\n");
    QVERIFY(e);
    SearchDialog *dialog = hiddenDialog(mw);
    QVERIFY(dialog);
    dialog->setInSelection(false);
    selectRange(e, 6, 10);
    QVERIFY(invoke(mw, "replace"));
    QCOMPARE(dialog->searchText(), QStringLiteral("beta"));
    QVERIFY(!dialog->inSelection());
}

// M2: Count, Mark All and Find All in selection took the stream span of a
// column selection (selectionRange) and counted "ab" outside the columns;
// Replace All already worked per row.
void TestE3Find::columnSelectionCountMarkFindAllAgreeWithReplaceAll()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *e = openWith(mw, dir, "cols.txt", "ab ab ab\nab ab ab\nab ab ab\n");
    QVERIFY(e);
    SearchDialog *dialog = hiddenDialog(mw);
    QVERIFY(dialog);
    selectRectangle(e, 0, 0, 2, 2);  // columns 0-2 ("ab") on three rows
    QVERIFY(e->isColumnSelectionActive());
    dialog->setSearchText("ab");
    dialog->setReplaceText("XY");
    dialog->setInSelection(true);

    const QString count = countAnswer(dialog);
    emit dialog->markAll();
    const int marked = e->markCount();
    emit dialog->findAllInCurrent();
    const int found = findAllRows(mw);
    qInfo() << "Count:" << count << " Mark All:" << marked << " Find All:" << found;
    QVERIFY(e->isColumnSelectionActive());
    emit dialog->replaceAll();
    qInfo() << "Replace All:" << mw.statusBar()->currentMessage();

    QCOMPARE(count, QStringLiteral("3 matches found"));
    QCOMPARE(marked, 3);
    QCOMPARE(found, 3);
    QCOMPARE(e->toPlainText(), QStringLiteral("XY ab ab\nXY ab ab\nXY ab ab\n"));
}

// Find All in Current Document ignored In selection altogether; Count and
// Mark All honoured an ordinary selection.
void TestE3Find::streamSelectionFindAllHonoursInSelection()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *e = openWith(mw, dir, "rows.txt", "ab ab ab\nab ab ab\nab ab ab\n");
    QVERIFY(e);
    SearchDialog *dialog = hiddenDialog(mw);
    QVERIFY(dialog);
    selectRange(e, 3, 14);  // "ab ab\nab ab"
    dialog->setSearchText("ab");
    dialog->setInSelection(true);
    emit dialog->findAllInCurrent();
    qInfo() << "Find All in selection rows:" << findAllRows(mw);
    QCOMPARE(findAllRows(mw), 4);
    QCOMPARE(countAnswer(dialog), QStringLiteral("4 matches found"));
    dialog->setInSelection(false);
    emit dialog->findAllInCurrent();
    QCOMPARE(findAllRows(mw), 9);
}

// m1: a reference whose URI is not file: had an empty path, which equals
// every untitled document's filePath(): the row showed that tab's text, and
// activating it went to the line in whatever editor was current.
void TestE3Find::referenceWithNonFileUriShowsTheUriAndDoesNothing()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *untitled = mw.currentEditor();  // the startup "Untitled 1"
    QVERIFY(untitled && untitled->document()->filePath().isEmpty());
    untitled->setPlainText("first\nsecond\nprivate note in an unsaved tab\n");
    Editor *code = openWith(mw, dir, "main.cpp", "int main() {}\nint x;\nint y;\n");
    QVERIFY(code);
    moveTo(code, 0);
    const QString uri = QStringLiteral("jdt://contents/rt.jar/java.lang/String.class");
    mw.showReferenceResults({Location{uri, 2, 4}});
    QStandardItemModel *model = resultsModel(mw);
    QVERIFY(model && model->rowCount() == 1);
    QStandardItem *group = model->item(0);
    QVERIFY(group->rowCount() == 1);
    qInfo() << "row label:" << group->child(0, 0)->text() << " row text:" << group->child(0, 1)->text();
    QVERIFY2(group->child(0, 1)->text().isEmpty(), "a non-file reference shows an untitled tab's text");
    QVERIFY2(group->child(0, 0)->text().contains(uri), "the row does not name the URI");

    auto *tree = mw.findChild<SearchResultsPanel *>()->findChild<QTreeView *>();
    emit tree->doubleClicked(group->child(0, 0)->index());
    QCOMPARE(mw.currentEditor(), code);
    QCOMPARE(code->cursorPosition(), 0);
}

// Gate m3: the In selection filter is a binary search over the sorted rows;
// it must agree with checking every row, edges and zero-length matches too.
void TestE3Find::rangesContainMatchesALinearScan()
{
    const QVector<QPair<int, int>> rows = {{2, 4}, {4, 6}, {10, 13}, {20, 21}};
    for (int start = 0; start <= 23; ++start) {
        for (int end = start; end <= 23; ++end) {
            bool linear = false;
            for (const QPair<int, int> &r : rows)
                linear = linear || (start >= r.first && end <= r.second);
            QVERIFY2(Editor::rangesContain(rows, start, end) == linear,
                     qPrintable(QStringLiteral("[%1, %2)").arg(start).arg(end)));
        }
    }
    QVERIFY(!Editor::rangesContain({}, 0, 0));
}

PRIMEEDIT_REGRESSION_MAIN(TestE3Find)
#include "test_e3_find.moc"
