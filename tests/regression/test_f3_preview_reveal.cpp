// F3 regression tests, T4 reveal (spec 2026-12-02-folder-pane.md §3.4, C7):
// the active tab's file is selected and scrolled into view in the tree, and
// nothing opens. Also the preview tab's italic title (§3.3.1) and Umar's R-m1
// note on View > Folder Pane with the dock tabified behind the Outline dock.
#include "test_f3_preview.h"

#include <QAction>
#include <QHelpEvent>
#include <QImage>
#include <QScrollBar>
#include <QToolTip>

#include "ui/theme.h"
#include "utils/settings.h"

using namespace f3;

namespace {

int indexOfPath(TabWidget *pane, const QString &path)
{
    return tabPaths(pane).indexOf(path);
}

// The row lies inside the viewport from top to bottom. Its width follows the
// indentation and the name, not the reveal, so it is not compared.
bool rowInView(QTreeView *tree, const QModelIndex &index)
{
    const QRect row = tree->visualRect(index);
    return row.isValid() && row.top() >= 0 && row.bottom() < tree->viewport()->height();
}

} // namespace

// A file several folders deep, far down its folder, becomes current: its
// folders expand and its row lies inside the viewport once loading ends.
// Nothing opens or activates: the tab count and the tree's signals stay.
void TestF3Preview::revealScrollsADeepFileIntoView()
{
    regression::TempDir tmp;
    const QString root = tmp.filePath("repo");
    const QString deep = root + "/d1/d2/d3/zz_deep.txt", other = tmp.filePath("outside.txt");
    for (int i = 0; i < 80; ++i) QVERIFY(makeFile(root + QStringLiteral("/d1/d2/d3/a%1.txt").arg(i, 2, 10, QChar('0'))));
    QVERIFY(makeFile(deep) && makeFile(other));
    MainWindow mw;
    mw.resize(900, 500);
    QVERIFY(showActive(mw));
    QString error;
    QVERIFY(mw.openFileQuietly(deep, &error) && mw.openFileQuietly(other, &error));
    QVERIFY(openOn(mw, root));
    QTreeView *tree = treeOf(mw);
    QSignalSpy clicked(tree, &QTreeView::clicked), doubled(tree, &QTreeView::doubleClicked);
    QSignalSpy activated(explorerOf(mw), &FileExplorer::fileActivated);
    const QStringList tabs = tabPaths(mw.tabWidget());

    mw.tabWidget()->setCurrentIndex(indexOfPath(mw.tabWidget(), deep));
    QTRY_COMPARE(tree->currentIndex(), modelOf(mw)->index(deep));
    QTRY_VERIFY(rowInView(tree, modelOf(mw)->index(deep)));
    QTest::qWait(300);  // a later listing or sort must not leave it out of view
    QVERIFY(rowInView(tree, modelOf(mw)->index(deep)));
    QVERIFY(tree->isExpanded(modelOf(mw)->index(root + "/d1/d2")));
    QCOMPARE(tabPaths(mw.tabWidget()), tabs);
    QCOMPARE(clicked.count() + doubled.count() + activated.count(), 0);
}

// A file outside the root, including one whose folder only shares the root's
// name as a prefix ("repo2" for "repo"), changes nothing in the tree.
void TestF3Preview::revealOutsideTheRootChangesNothing()
{
    regression::TempDir tmp;
    const QString root = tmp.filePath("repo");
    const QString inside = root + "/sub/in.txt", marker = root + "/m.txt";
    const QString twin = tmp.filePath("repo2/sub/in.txt"), far = tmp.filePath("far/in.txt");
    QVERIFY(makeFile(inside) && makeFile(marker) && makeFile(twin) && makeFile(far));
    MainWindow mw;
    QVERIFY(showActive(mw));
    QString error;
    QVERIFY(mw.openFileQuietly(twin, &error) && mw.openFileQuietly(far, &error));
    QVERIFY(openOn(mw, root));
    QTreeView *tree = treeOf(mw);
    QTRY_VERIFY(modelOf(mw)->index(marker).isValid());
    tree->setCurrentIndex(modelOf(mw)->index(marker));
    const QModelIndex sub = modelOf(mw)->index(root + "/sub");

    for (const QString &path : {twin, far}) {
        mw.tabWidget()->setCurrentIndex(indexOfPath(mw.tabWidget(), path));
        QTest::qWait(200);
        QCOMPARE(tree->currentIndex(), modelOf(mw)->index(marker));
        QVERIFY(!tree->isExpanded(sub));
    }
}

// A file hidden by the filter box changes nothing either.
void TestF3Preview::revealOfAFilteredFileChangesNothing()
{
    regression::TempDir tmp;
    const QString root = tmp.filePath("repo");
    const QString hidden = root + "/sub/hidden.txt", kept = root + "/kept_zzz.txt";
    const QString outside = tmp.filePath("outside.txt");
    QVERIFY(makeFile(hidden) && makeFile(kept) && makeFile(outside));
    MainWindow mw;
    QVERIFY(showActive(mw));
    QString error;
    QVERIFY(mw.openFileQuietly(hidden, &error) && mw.openFileQuietly(kept, &error)
            && mw.openFileQuietly(outside, &error));
    QVERIFY(openOn(mw, root));
    explorerOf(mw)->setFilter(QStringLiteral("zzz"));
    QTreeView *tree = treeOf(mw);
    mw.tabWidget()->setCurrentIndex(indexOfPath(mw.tabWidget(), kept));  // a file the filter keeps
    QTRY_COMPARE(tree->currentIndex(), modelOf(mw)->index(kept));
    const QModelIndex sub = modelOf(mw)->index(root + "/sub");

    mw.tabWidget()->setCurrentIndex(indexOfPath(mw.tabWidget(), hidden));
    QTest::qWait(200);
    QCOMPARE(tree->currentIndex(), modelOf(mw)->index(kept));
    QVERIFY(!tree->isExpanded(sub));
}

// §3.3.1: the preview's title is painted in italics (a grab() differs from
// the same tab once pinned, inside that tab only) and its tooltip says so.
void TestF3Preview::previewTitleIsItalicAndTooltipSaysPreview()
{
    regression::TempDir tmp;
    const QString a = tmp.filePath("a_long_enough_name.txt");
    QVERIFY(makeFile(a));
    MainWindow mw;
    QVERIFY(openOn(mw, tmp.path()));
    QVERIFY(clickRow(mw, a));
    QTRY_COMPARE(previewIndexes(mw.tabWidget()), QList<int>{0});
    TabBar *bar = barOf(mw.tabWidget());
    QVERIFY(bar->isTabItalic(0));
    QHelpEvent help(QEvent::ToolTip, bar->tabRect(0).center(), bar->mapToGlobal(bar->tabRect(0).center()));
    QApplication::sendEvent(bar, &help);
    QTRY_VERIFY(QToolTip::text().contains(QStringLiteral("(preview)")));
    QVERIFY(QToolTip::text().contains(QStringLiteral("a_long_enough_name.txt")));
    const QRect italicRect = bar->tabRect(0);
    const QImage italic = bar->grab(italicRect).toImage();

    mw.saveFile();  // pins
    QVERIFY(!bar->isTabItalic(0));
    QTRY_COMPARE(bar->tabRect(0).height(), italicRect.height());
    const QImage upright = bar->grab(italicRect).toImage();
    QCOMPARE(upright.size(), italic.size());
    QVERIFY(upright != italic);
    QApplication::sendEvent(bar, &help);
    QTRY_VERIFY(!QToolTip::text().contains(QStringLiteral("(preview)")));
}

// R-m1 (F1 gate): View > Folder Pane on a pane tabified behind the Outline
// dock hides it. (Measured on Qt 6.2.4: the dock behind is moved off-screen,
// not hidden, so it still reports isVisible(); the case that tells isHidden()
// from !isVisible() is the next one.)
void TestF3Preview::viewFolderPaneHidesADockTabifiedBehindTheOutline()
{
    regression::TempDir tmp;
    MainWindow mw;
    QVERIFY(showActive(mw));
    auto *outline = mw.findChild<QDockWidget *>(QStringLiteral("markdownOutlineDock"));
    QVERIFY(outline);
    outline->show();
    mw.setFolderRoot(tmp.path(), true);
    QDockWidget *dock = folderDock(mw);
    mw.tabifyDockWidget(outline, dock);
    outline->raise();
    QCOMPARE(mw.tabifiedDockWidgets(dock), QList<QDockWidget *>{outline});
    QVERIFY(!dock->isHidden());
    QAction *pane = mw.findChild<QAction *>(QStringLiteral("folderPaneAction"));
    QVERIFY(pane->isChecked());

    pane->trigger();
    QVERIFY(!pane->isChecked());
    QVERIFY(dock->isHidden());
}

// R-m1: a shown dock in a window not yet shown has isVisible() == false. The
// user's uncheck must still hide it, not re-check it.
void TestF3Preview::viewFolderPaneHidesADockInAWindowNotYetShown()
{
    regression::TempDir tmp;
    MainWindow mw;
    mw.setFolderRoot(tmp.path(), true);
    QDockWidget *dock = folderDock(mw);
    QAction *pane = mw.findChild<QAction *>(QStringLiteral("folderPaneAction"));
    QVERIFY(!dock->isVisible());
    QVERIFY(!dock->isHidden());
    QVERIFY(pane->isChecked());

    pane->trigger();
    QVERIFY(!pane->isChecked());
    QVERIFY(dock->isHidden());
}

// Umar's F1/theme note (PR #65): the selected row is one colour, the theme's
// selection colour, from the indentation to the end of the name cell, in
// both the light and the dark theme. Fusion paints the item cell up to 3
// units per channel off the stylesheet colour; the two-tone defect was the
// default palette highlight (#308cc6) in the indentation.
static bool near(const QColor &a, const QColor &b)
{
    return qAbs(a.red() - b.red()) <= 8 && qAbs(a.green() - b.green()) <= 8 && qAbs(a.blue() - b.blue()) <= 8;
}

void TestF3Preview::selectedRowIsOneColourInBothThemes()
{
    regression::TempDir tmp;
    const QString file = tmp.filePath("src/main.cpp");
    QVERIFY(makeFile(file));
    for (const QString &name : {QStringLiteral("Default Light"), QStringLiteral("Default Dark")}) {
        Settings::instance().setTheme(name);
        ThemeManager::instance().applyTheme(name);
        MainWindow mw;
        QVERIFY(openOn(mw, tmp.path()));
        QVERIFY(clickRow(mw, tmp.filePath("src")));
        QVERIFY(clickRow(mw, file));
        QTreeView *tree = treeOf(mw);
        QTRY_COMPARE(tree->currentIndex(), modelOf(mw)->index(file));
        const QRect row = tree->visualRect(modelOf(mw)->index(file));
        QTest::mouseMove(tree->viewport(), QPoint(row.center().x(), tree->viewport()->height() - 2));  // no hover tint
        QTest::qWait(100);
        const QImage image = tree->viewport()->grab().toImage();
        const QColor indent = image.pixelColor(2, row.center().y());
        const QColor cell = image.pixelColor(row.right() - 2, row.center().y());
        const QColor theme = ThemeManager::instance().currentTheme().selectionBackground;
        QVERIFY2(near(indent, theme) && near(cell, theme),
                 qPrintable(name + ": indent " + indent.name() + ", cell " + cell.name() + ", theme " + theme.name()));
    }
    Settings::instance().setTheme(QStringLiteral("Default Light"));
    ThemeManager::instance().applyTheme(QStringLiteral("Default Light"));
}
