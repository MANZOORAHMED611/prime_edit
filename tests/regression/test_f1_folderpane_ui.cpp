// F1 regression tests, the dock, its actions and the FileExplorer fixes
// (spec 2026-12-02-folder-pane.md §3.1, §3.5 missing folder, §3.6 styling).
// The suite's class is in test_f1_folderpane.h; T1 and T2 are in
// test_f1_folderpane.cpp.
#include "test_f1_folderpane.h"

#include "ui/theme.h"

#include <QMenu>
#include <QMenuBar>

using namespace f1;

namespace {

QMenu *topMenu(MainWindow &mw, const QString &title)
{
    for (QAction *action : mw.menuBar()->actions()) {
        if (action->menu() && action->text().remove('&') == title) return action->menu();
    }
    return nullptr;
}

QToolButton *buttonWithTip(FileExplorer *explorer, const QString &tip)
{
    for (QToolButton *button : explorer->findChildren<QToolButton *>(QString(), Qt::FindDirectChildrenOnly)) {
        if (button->toolTip() == tip) return button;
    }
    return nullptr;
}

} // namespace

// §3.1: a "Folder" dock on the left, hidden, holding one FileExplorer with no
// root; View > Folder Pane checkable with no shortcut; File > Open Folder...
// right after Open Recent, then Close Folder, disabled without a root.
void TestF1FolderPane::dockIsCreatedHiddenOnTheLeft()
{
    MainWindow mw;
    F1_REQUIRE_PANE(mw);
    QVERIFY(showActive(mw));
    QDockWidget *dock = folderDock(mw);
    QVERIFY(dock);
    QCOMPARE(dock->windowTitle(), QStringLiteral("Folder"));
    QCOMPARE(mw.dockWidgetArea(dock), Qt::LeftDockWidgetArea);
    QVERIFY(!dock->isVisible());
    QVERIFY(explorerOf(mw));
    QVERIFY(explorerOf(mw)->rootPath().isEmpty());
    QVERIFY(mw.folderRoot().isEmpty());

    QAction *pane = actionNamed(mw, "folderPaneAction");
    QVERIFY(pane);
    QVERIFY(pane->isCheckable());
    QVERIFY(!pane->isChecked());
    QVERIFY(pane->shortcut().isEmpty());
    QVERIFY(topMenu(mw, QStringLiteral("View"))->actions().contains(pane));

    QAction *close = actionNamed(mw, "closeFolderAction");
    QVERIFY(close);
    QVERIFY(!close->isEnabled());
    const QList<QAction *> items = topMenu(mw, QStringLiteral("File"))->actions();
    int recent = -1;
    for (int i = 0; i < items.size(); ++i) {
        if (items[i]->menu() && items[i]->text().remove('&') == QStringLiteral("Open Recent")) recent = i;
    }
    QVERIFY(recent >= 0);
    QCOMPARE(items.value(recent + 1), actionNamed(mw, "openFolderAction"));
    QCOMPARE(items.value(recent + 2), close);
}

void TestF1FolderPane::setFolderRootShowsAndCloseFolderClears()
{
    regression::TempDir tmp;
    const QString dir = tmp.filePath(QStringLiteral("project"));
    QVERIFY(QDir().mkpath(dir));
    MainWindow mw;
    F1_REQUIRE_PANE(mw);
    QVERIFY(showActive(mw));
    const QStringList tabs = tabPaths(mw);
    QAction *pane = actionNamed(mw, "folderPaneAction");
    QAction *close = actionNamed(mw, "closeFolderAction");

    mw.setFolderRoot(dir, true);
    QCOMPARE(mw.folderRoot(), dir);
    QCOMPARE(explorerOf(mw)->rootPath(), dir);
    QVERIFY(pane->isChecked());
    QVERIFY(folderDock(mw)->isVisible());
    QVERIFY(close->isEnabled());

    close->trigger();  // the root is cleared and the pane hidden; tabs are not touched
    QVERIFY(mw.folderRoot().isEmpty());
    QVERIFY(explorerOf(mw)->rootPath().isEmpty());
    QVERIFY(!pane->isChecked());
    QVERIFY(!folderDock(mw)->isVisible());
    QVERIFY(!close->isEnabled());
    QCOMPARE(tabPaths(mw), tabs);

    mw.setFolderRoot(dir, false);  // show=false leaves the pane as it is
    QCOMPARE(mw.folderRoot(), dir);
    QVERIFY(!pane->isChecked());
    QVERIFY(!folderDock(mw)->isVisible());
}

// Checking View > Folder Pane with no root opens the Open Folder dialog;
// cancelling it unchecks the action again. With a root, no dialog.
void TestF1FolderPane::checkingWithNoRootAsksAndCancelUnchecks()
{
    regression::TempDir tmp;
    const QString dir = tmp.filePath(QStringLiteral("project"));
    QVERIFY(QDir().mkpath(dir));
    MainWindow mw;
    F1_REQUIRE_PANE(mw);
    QVERIFY(showActive(mw));
    QAction *pane = actionNamed(mw, "folderPaneAction");
    {
        FolderDialogAnswer cancel{QString()};
        pane->trigger();
        QVERIFY(cancel.shown);
    }
    QVERIFY(!pane->isChecked());
    QVERIFY(mw.folderRoot().isEmpty());
    QVERIFY(!folderDock(mw)->isVisible());
    {
        FolderDialogAnswer pick{dir};
        pane->trigger();
        QVERIFY(pick.shown);
    }
    QCOMPARE(mw.folderRoot(), dir);
    QVERIFY(pane->isChecked());
    QVERIFY(folderDock(mw)->isVisible());

    {
        ModalGuard modals;  // with a root, toggling asks nothing
        pane->trigger();
        QVERIFY(!folderDock(mw)->isVisible());
        QCOMPARE(mw.folderRoot(), dir);
        pane->trigger();
        QVERIFY(folderDock(mw)->isVisible());
        QCOMPARE(modals.seen, QStringList());
    }

    const QString other = tmp.filePath(QStringLiteral("other"));
    QVERIFY(QDir().mkpath(other));
    {
        FolderDialogAnswer pick{other};
        actionNamed(mw, "openFolderAction")->trigger();
        QVERIFY(pick.shown);
    }
    QCOMPARE(mw.folderRoot(), other);
}

void TestF1FolderPane::dockCloseButtonUnchecks()
{
    regression::TempDir tmp;
    MainWindow mw;
    F1_REQUIRE_PANE(mw);
    QVERIFY(showActive(mw));
    mw.setFolderRoot(tmp.path(), true);
    QVERIFY(folderDock(mw)->isVisible());
    folderDock(mw)->close();  // what the dock's close button does
    QVERIFY(!actionNamed(mw, "folderPaneAction")->isChecked());
    QVERIFY(!folderDock(mw)->isVisible());
    QCOMPARE(mw.folderRoot(), tmp.path());
}

// With the Markdown Outline dock shown, the two stack; they are not tabified.
void TestF1FolderPane::stacksWithTheOutlineDock()
{
    regression::TempDir tmp;
    MainWindow mw;
    F1_REQUIRE_PANE(mw);
    QVERIFY(showActive(mw));
    auto *outline = mw.findChild<QDockWidget *>(QStringLiteral("markdownOutlineDock"));
    QVERIFY(outline);
    outline->show();
    mw.setFolderRoot(tmp.path(), true);
    QCOMPARE(mw.dockWidgetArea(outline), Qt::LeftDockWidgetArea);
    QCOMPARE(mw.dockWidgetArea(folderDock(mw)), Qt::LeftDockWidgetArea);
    QVERIFY(mw.tabifiedDockWidgets(folderDock(mw)).isEmpty());
    QVERIFY(outline->isVisible());
    QVERIFY(folderDock(mw)->isVisible());
}

// §3.5: a folder that is missing is kept as the root (F2 restores it so), and
// opening the pane shows "Folder not found: <path>" as plain text.
void TestF1FolderPane::missingFolderIsKeptAndShownAsNotFound()
{
    regression::TempDir tmp;
    const QString missing = tmp.filePath(QStringLiteral("<b>unmounted</b>/drive"));
    MainWindow mw;
    F1_REQUIRE_PANE(mw);
    QVERIFY(showActive(mw));
    mw.setFolderRoot(missing, false);
    QCOMPARE(mw.folderRoot(), missing);
    QVERIFY(!folderDock(mw)->isVisible());
    QVERIFY(actionNamed(mw, "closeFolderAction")->isEnabled());

    ModalGuard modals;
    actionNamed(mw, "folderPaneAction")->trigger();  // a root is set: no dialog
    QVERIFY(folderDock(mw)->isVisible());
    QCOMPARE(modals.seen, QStringList());
    auto *label = explorerOf(mw)->findChild<QLabel *>(QStringLiteral("folderPathLabel"));
    QVERIFY(label);
    QCOMPARE(label->text(), QStringLiteral("Folder not found: ") + missing);
    QCOMPARE(label->textFormat(), Qt::PlainText);
    QVERIFY(explorerOf(mw)->findChild<QTreeView *>()->isHidden());
}

// §3.1/§3.6: no root until one is set; Go Up is gone; the buttons are the
// toolbar's icons: Open Folder, Refresh, Collapse All.
void TestF1FolderPane::explorerHasNoRootAndIconButtons()
{
    FileExplorer explorer;
    QVERIFY(explorer.rootPath().isEmpty());
    QVERIFY(explorer.findChild<QTreeView *>()->isHidden());
    QStringList tips;
    for (QToolButton *button : explorer.findChildren<QToolButton *>(QString(), Qt::FindDirectChildrenOnly)) {
        tips << button->toolTip();
        QVERIFY2(!button->icon().isNull(), qPrintable(button->toolTip()));
        QCOMPARE(button->toolButtonStyle(), Qt::ToolButtonIconOnly);
    }
    QCOMPARE(tips, (QStringList{QStringLiteral("Open Folder"), QStringLiteral("Refresh"),
                                QStringLiteral("Collapse All")}));
}

// The pane's Open Folder button goes through the window's one entry point.
void TestF1FolderPane::explorerOpenFolderButtonUsesTheWindowDialog()
{
    regression::TempDir tmp;
    const QString dir = tmp.filePath(QStringLiteral("project"));
    QVERIFY(QDir().mkpath(dir));
    MainWindow mw;
    F1_REQUIRE_PANE(mw);
    QVERIFY(showActive(mw));
    QToolButton *open = buttonWithTip(explorerOf(mw), QStringLiteral("Open Folder"));
    QVERIFY(open);
    {
        FolderDialogAnswer pick{dir};
        open->click();
        QVERIFY(pick.shown);
    }
    QCOMPARE(mw.folderRoot(), dir);
    QVERIFY(actionNamed(mw, "closeFolderAction")->isEnabled());
}

// A single click on a folder expands or collapses it and never changes the
// root, nor does a double-click. A click or a double-click on a file opens it
// as a tab through the window (preview tabs are F3).
void TestF1FolderPane::clickingAFolderTogglesItAndAFileOpensIt()
{
    regression::TempDir tmp;
    const QString root = tmp.filePath(QStringLiteral("project"));
    const QString sub = root + QStringLiteral("/sub");
    QVERIFY(QDir().mkpath(sub));
    QVERIFY(makeFile(sub + QStringLiteral("/inner.txt")));
    QVERIFY(makeFile(root + QStringLiteral("/one.txt")));
    QVERIFY(makeFile(root + QStringLiteral("/two.txt")));
    MainWindow mw;
    F1_REQUIRE_PANE(mw);
    mw.setFolderRoot(root, true);
    QVERIFY(showActive(mw));
    auto *tree = explorerOf(mw)->findChild<QTreeView *>();
    auto *model = qobject_cast<QFileSystemModel *>(tree->model());
    QTRY_COMPARE(model->rowCount(model->index(root)), 3);
    const QModelIndex folder = model->index(sub);
    QTRY_VERIFY(tree->visualRect(folder).isValid());

    QTest::mouseClick(tree->viewport(), Qt::LeftButton, {}, tree->visualRect(folder).center());
    QVERIFY(tree->isExpanded(folder));
    QTest::qWait(QApplication::doubleClickInterval() + 50);
    QTest::mouseClick(tree->viewport(), Qt::LeftButton, {}, tree->visualRect(folder).center());
    QVERIFY(!tree->isExpanded(folder));
    doubleClick(tree->viewport(), tree->visualRect(folder).center());
    QCOMPARE(mw.folderRoot(), root);
    QCOMPARE(explorerOf(mw)->rootPath(), root);

    QTest::qWait(QApplication::doubleClickInterval() + 50);
    const QModelIndex one = model->index(root + QStringLiteral("/one.txt"));
    QTest::mouseClick(tree->viewport(), Qt::LeftButton, {}, tree->visualRect(one).center());
    QTRY_COMPARE(tabPaths(mw), QStringList{root + QStringLiteral("/one.txt")});
    QTest::qWait(QApplication::doubleClickInterval() + 50);
    const QModelIndex two = model->index(root + QStringLiteral("/two.txt"));
    doubleClick(tree->viewport(), tree->visualRect(two).center());
    // F3 (§3.3): one.txt was a preview tab, which the double-click's first
    // click replaces; the double-click then pins two.txt.
    QTRY_COMPARE(tabPaths(mw), QStringList{root + QStringLiteral("/two.txt")});
    QVERIFY(!qobject_cast<Editor *>(mw.tabWidget()->widget(0))->isPreviewTab());
    QCOMPARE(mw.folderRoot(), root);
}

// §3.6: the pane takes the current theme's colours, not a hard-coded dark
// label, and re-applies them on a theme switch and on themesChanged.
void TestF1FolderPane::explorerFollowsTheTheme()
{
    const Theme previous = ThemeManager::instance().currentTheme();
    FileExplorer explorer;
    ThemeManager::instance().applyTheme(Theme::defaultDark());
    QVERIFY(explorer.styleSheet().contains(Theme::defaultDark().background.name()));
    ThemeManager::instance().applyTheme(Theme::defaultLight());
    QVERIFY(explorer.styleSheet().contains(Theme::defaultLight().background.name()));
    QVERIFY(!explorer.styleSheet().contains(QStringLiteral("#2d2d2d")));

    explorer.setStyleSheet(QString());
    emit ThemeManager::instance().themesChanged();
    QVERIFY(explorer.styleSheet().contains(Theme::defaultLight().background.name()));
    ThemeManager::instance().applyTheme(previous);
}

// M1: the dock's own toggleViewAction would show the pane behind View >
// Folder Pane's back (no root, no dialog, action unchecked), and
// QMainWindow::createPopupMenu lists every dock's toggle on a right-click.
void TestF1FolderPane::popupMenuHasNoFolderDockToggle()
{
    MainWindow mw;
    F1_REQUIRE_PANE(mw);
    QVERIFY(showActive(mw));
    QScopedPointer<QMenu> menu(mw.createPopupMenu());
    QVERIFY(menu);
    for (QAction *action : menu->actions()) {
        QVERIFY2(!(action->isVisible() && action == folderDock(mw)->toggleViewAction()),
                 qPrintable(action->text()));
    }
}

// m2: the state F2 restores for a missing folder (root kept, action checked
// as the saved intent, dock hidden). The user's first click on View > Folder
// Pane shows the pane and keeps the action checked.
void TestF1FolderPane::checkedButHiddenPaneShowsOnTheFirstClick()
{
    regression::TempDir tmp;
    const QString missing = tmp.filePath(QStringLiteral("unmounted"));
    MainWindow mw;
    F1_REQUIRE_PANE(mw);
    QVERIFY(showActive(mw));
    QAction *pane = actionNamed(mw, "folderPaneAction");
    mw.setFolderRoot(missing, false);
    pane->setChecked(true);
    QVERIFY(!folderDock(mw)->isVisible());

    ModalGuard modals;
    pane->trigger();
    QVERIFY(pane->isChecked());
    QVERIFY(folderDock(mw)->isVisible());
    QCOMPARE(explorerOf(mw)->findChild<QLabel *>(QStringLiteral("folderPathLabel"))->text(),
             QStringLiteral("Folder not found: ") + missing);
    QCOMPARE(modals.seen, QStringList());
}

// m3: Refresh on a "Folder not found" root checks the folder again, so a
// drive mounted later appears without Close Folder and Open Folder.
void TestF1FolderPane::refreshFindsAFolderMountedLater()
{
    regression::TempDir tmp;
    const QString later = tmp.filePath(QStringLiteral("later"));
    MainWindow mw;
    F1_REQUIRE_PANE(mw);
    QVERIFY(showActive(mw));
    mw.setFolderRoot(later, true);
    auto *tree = explorerOf(mw)->findChild<QTreeView *>();
    QVERIFY(tree->isHidden());

    QVERIFY(QDir().mkpath(later));
    QVERIFY(makeFile(later + QStringLiteral("/found.txt")));
    QToolButton *refresh = nullptr;
    for (QToolButton *button : explorerOf(mw)->findChildren<QToolButton *>(QString(), Qt::FindDirectChildrenOnly)) {
        if (button->toolTip() == QStringLiteral("Refresh")) refresh = button;
    }
    QVERIFY(refresh);
    refresh->click();
    QVERIFY(!tree->isHidden());
    QVERIFY(!explorerOf(mw)->findChild<QLabel *>(QStringLiteral("folderPathLabel"))->text()
                 .startsWith(QStringLiteral("Folder not found")));
    auto *model = qobject_cast<QFileSystemModel *>(tree->model());
    QTRY_COMPARE(model->rowCount(model->index(later)), 1);
}
