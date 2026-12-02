// F3 regression tests, T4 when the reveal stops following the tree (spec
// 2026-12-02-folder-pane.md §3.4; Umar's output gate on PR #65, M1 and m2).
// A reveal keeps the file in view while its folders load and sort, and stops
// for good as soon as the user acts on the tree: expanding or collapsing a
// folder, Collapse All, moving the selection, or scrolling.
#include "test_f3_preview.h"

#include <QScrollBar>
#include <QToolButton>

using namespace f3;

namespace {

int indexOfPath(TabWidget *pane, const QString &path)
{
    return tabPaths(pane).indexOf(path);
}

bool rowInView(QTreeView *tree, const QModelIndex &index)
{
    const QRect row = tree->visualRect(index);
    return row.isValid() && row.top() >= 0 && row.bottom() < tree->viewport()->height();
}

// Selects path's tab, so the tree reveals path, and waits until it shows it.
bool revealByTab(MainWindow &mw, const QString &path)
{
    mw.tabWidget()->setCurrentIndex(indexOfPath(mw.tabWidget(), path));
    QTreeView *tree = treeOf(mw);
    return QTest::qWaitFor([&]() {
        return tree->currentIndex() == modelOf(mw)->index(path) && rowInView(tree, modelOf(mw)->index(path));
    }, 5000);
}

// A click on a folder's expand arrow, as a user makes it: it expands the
// folder and leaves the current index where it was.
void clickArrowOf(QTreeView *tree, const QModelIndex &folder)
{
    const QRect row = tree->visualRect(folder);
    QTest::mouseClick(tree->viewport(), Qt::LeftButton, {},
                      QPoint(row.x() - tree->indentation() / 2, row.center().y()));
}

// A new file in folder: the model lists it, then sorts (layoutChanged).
bool addFileAndWait(MainWindow &mw, const QString &path)
{
    if (!makeFile(path)) return false;
    const bool listed = QTest::qWaitFor([&]() { return modelOf(mw)->index(path).isValid(); }, 5000);
    QTest::qWait(300);  // the delayed sort that follows a listing
    return listed;
}

} // namespace

// M1 (1): the user expands a folder above the revealed file with its arrow.
// Once that folder is listed and sorted, its row is still in view: the
// reveal does not scroll back to the file.
void TestF3Preview::revealStopsWhenTheUserExpandsAFolder()
{
    regression::TempDir tmp;
    const QString root = tmp.filePath("repo"), target = root + "/b4.txt", other = tmp.filePath("o.txt");
    for (int i = 0; i < 60; ++i) QVERIFY(makeFile(root + QStringLiteral("/aaa_dir/f%1.txt").arg(i, 2, 10, QChar('0'))));
    for (int i = 0; i < 5; ++i) QVERIFY(makeFile(root + QStringLiteral("/b%1.txt").arg(i)));
    QVERIFY(makeFile(other));
    MainWindow mw;
    mw.resize(900, 500);
    QVERIFY(showActive(mw));
    QString error;
    QVERIFY(mw.openFileQuietly(target, &error) && mw.openFileQuietly(other, &error));
    QVERIFY(openOn(mw, root));
    QVERIFY(revealByTab(mw, target));
    QTreeView *tree = treeOf(mw);
    const QModelIndex folder = modelOf(mw)->index(root + "/aaa_dir");
    QVERIFY(rowInView(tree, folder));

    clickArrowOf(tree, folder);
    QVERIFY(tree->isExpanded(folder));
    QCOMPARE(tree->currentIndex(), modelOf(mw)->index(target));  // the arrow selects nothing
    QTRY_COMPARE(modelOf(mw)->rowCount(modelOf(mw)->index(root + "/aaa_dir")), 60);
    QTest::qWait(500);  // the listing's delayed sort
    QVERIFY(rowInView(tree, modelOf(mw)->index(root + "/aaa_dir")));  // by path: the sort moved rows
}

// M1 (2): after Collapse All, a change in the revealed file's folder (a new
// file there, so the model sorts again) does not expand its folders again.
void TestF3Preview::revealStopsOnCollapseAll()
{
    regression::TempDir tmp;
    const QString root = tmp.filePath("repo"), target = root + "/deep/x/y/t.txt", other = tmp.filePath("o.txt");
    QVERIFY(makeFile(target) && makeFile(other));
    MainWindow mw;
    QVERIFY(showActive(mw));
    QString error;
    QVERIFY(mw.openFileQuietly(target, &error) && mw.openFileQuietly(other, &error));
    QVERIFY(openOn(mw, root));
    QVERIFY(revealByTab(mw, target));
    QTreeView *tree = treeOf(mw);
    const QModelIndex deep = modelOf(mw)->index(root + "/deep"), x = modelOf(mw)->index(root + "/deep/x");
    QVERIFY(tree->isExpanded(x));

    QToolButton *collapseAll = nullptr;
    for (QToolButton *button : explorerOf(mw)->findChildren<QToolButton *>()) {
        if (button->toolTip() == QStringLiteral("Collapse All")) collapseAll = button;
    }
    QVERIFY(collapseAll);
    collapseAll->click();
    QVERIFY(!tree->isExpanded(deep) && !tree->isExpanded(x));

    QVERIFY(addFileAndWait(mw, root + "/deep/x/y/new.txt"));
    QVERIFY(addFileAndWait(mw, root + "/new_root.txt"));
    QVERIFY(!tree->isExpanded(deep));
    QVERIFY(!tree->isExpanded(x));
}

// m2: the two stops that existed before M1. Moving the selection with the
// keyboard, or scrolling, ends the follow: a later sort leaves the user's
// row selected and the scroll position where the user put it.
void TestF3Preview::revealStopsOnSelectionChangeOrScroll()
{
    regression::TempDir tmp;
    const QString root = tmp.filePath("repo"), target = root + "/zz_target.txt", other = tmp.filePath("o.txt");
    for (int i = 0; i < 60; ++i) QVERIFY(makeFile(root + QStringLiteral("/a%1.txt").arg(i, 2, 10, QChar('0'))));
    QVERIFY(makeFile(target) && makeFile(other));
    MainWindow mw;
    mw.resize(900, 500);
    QVERIFY(showActive(mw));
    QString error;
    QVERIFY(mw.openFileQuietly(target, &error) && mw.openFileQuietly(other, &error));
    QVERIFY(openOn(mw, root));
    QTreeView *tree = treeOf(mw);

    QVERIFY(revealByTab(mw, target));
    tree->setFocus();
    QTest::keyClick(tree, Qt::Key_Up);  // the user selects the row above
    const QString chosen = modelOf(mw)->filePath(tree->currentIndex());  // a path: a sort moves rows
    QVERIFY(chosen != target);
    QVERIFY(addFileAndWait(mw, root + "/zz_zz.txt"));
    QCOMPARE(modelOf(mw)->filePath(tree->currentIndex()), chosen);

    mw.tabWidget()->setCurrentIndex(indexOfPath(mw.tabWidget(), other));
    QVERIFY(revealByTab(mw, target));
    tree->verticalScrollBar()->triggerAction(QAbstractSlider::SliderToMinimum);  // as a user's scroll
    QCOMPARE(tree->verticalScrollBar()->value(), 0);
    QVERIFY(addFileAndWait(mw, root + "/zz_zzz.txt"));
    QCOMPARE(tree->verticalScrollBar()->value(), 0);
}
