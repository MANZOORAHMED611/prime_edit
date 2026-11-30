// UI sweep suite, first half: split panes, tab menus, Close All and keyboard
// focus (sweep bugs B1, B5, B6, B7, B15).
#include "test_ui_sweep.h"

#include <QContextMenuEvent>
#include <QSplitter>
#include <QTabBar>

using namespace sweep;

namespace {

// main.cpp in pane 1 and README.md moved to pane 2, which is current: the
// sweep's state h.
bool openSplitState(MainWindow &mw, const regression::TempDir &dir)
{
    const QString left = dir.filePath("main.cpp");
    const QString right = dir.filePath("README.md");
    if (!regression::writeBytes(left, "int main()\n{\n    return 0;\n}\n")) return false;
    if (!regression::writeBytes(right, "# Title\n\ntext\n")) return false;
    if (!mw.openFile(left) || !mw.openFile(right)) return false;
    return QMetaObject::invokeMethod(&mw, "moveToOtherView", Qt::DirectConnection) && mw.isSplit();
}

// A right-click on tab `index` of `tw`, choosing `item` from the tab menu.
// The choice runs after QMenu::exec returns, inside TabBar::contextMenuEvent.
bool chooseFromTabMenu(TabWidget *tw, int index, const QString &item)
{
    QTabBar *bar = tw->tabBar();
    const QPoint pos = bar->tabRect(index).center();
    PopupChooser chooser(item);
    QContextMenuEvent event(QContextMenuEvent::Mouse, pos, bar->mapToGlobal(pos));
    QApplication::sendEvent(bar, &event);
    return chooser.sawItem() && chooser.itemEnabled();
}

// Lets deferred deletes and queued calls run, as returning to the loop would.
void settle()
{
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QTest::qWait(50);
}

QStringList tabTitles(TabWidget *tw)
{
    QStringList titles;
    for (int i = 0; tw && i < tw->count(); ++i) titles << tw->tabText(i);
    return titles;
}

} // namespace

// B1: Close on the last tab of pane 2, from that tab's own menu, unsplit and
// deleted the pane, and its tab bar, while the bar's menu was still on the
// stack: free(): invalid size.
void TestUiSweep::closingLastPane2TabFromItsMenuKeepsRunning()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    QVERIFY(openSplitState(mw, dir));
    TabWidget *pane2 = secondPane(mw);
    QVERIFY(pane2);
    QCOMPARE(pane2->count(), 1);

    QVERIFY(chooseFromTabMenu(pane2, 0, QStringLiteral("Close")));
    settle();
    QVERIFY(!mw.isSplit());
    QVERIFY2(tabTitles(mw.tabWidget()).contains(QStringLiteral("main.cpp")),
             qPrintable(tabTitles(mw.tabWidget()).join(", ")));
    QVERIFY(!tabTitles(mw.tabWidget()).contains(QStringLiteral("README.md")));
}

// B1: Close All from pane 2's tab menu takes the same path.
void TestUiSweep::closeAllFromPane2TabMenuKeepsRunning()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    QVERIFY(openSplitState(mw, dir));
    TabWidget *pane2 = secondPane(mw);
    QVERIFY(pane2);

    QVERIFY(chooseFromTabMenu(pane2, 0, QStringLiteral("Close All")));
    settle();
    QVERIFY(!mw.isSplit());
    QVERIFY(tabTitles(mw.tabWidget()).contains(QStringLiteral("main.cpp")));
}

// B5: after startup, open and new, keyboard focus stayed on the tab bar, so
// typing did nothing until the user clicked into the text.
void TestUiSweep::openNewAndStartupFocusTheEditor()
{
    regression::TempDir dir;
    const QString path = dir.filePath("notes.txt");
    QVERIFY(regression::writeBytes(path, "one\ntwo\n"));
    MainWindow mw;
    QVERIFY(showActive(mw));
    QTRY_VERIFY2(hasFocusIn(mw.currentEditor()), qPrintable("startup: " + focusName()));

    Editor *opened = mw.openFile(path);
    QVERIFY(opened);
    QTRY_VERIFY2(hasFocusIn(opened), qPrintable("open: " + focusName()));

    mw.tabWidget()->tabBar()->setFocus();
    mw.newFile();
    QTRY_VERIFY2(hasFocusIn(mw.currentEditor()), qPrintable("new: " + focusName()));
}

// B5: choosing a tab left focus on the tab bar.
void TestUiSweep::switchingTabsFocusesTheEditor()
{
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *first = mw.currentEditor();
    mw.newFile();
    mw.tabWidget()->tabBar()->setFocus();
    QTRY_VERIFY(mw.tabWidget()->tabBar()->hasFocus());
    mw.tabWidget()->setCurrentIndex(0);
    QTRY_VERIFY2(hasFocusIn(first), qPrintable(focusName()));
}

// B5: Close Split focused the tab widget, not its current editor.
void TestUiSweep::closeSplitFocusesTheEditor()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    QVERIFY(openSplitState(mw, dir));
    QVERIFY(QMetaObject::invokeMethod(&mw, "closeSplit", Qt::DirectConnection));
    QVERIFY(!mw.isSplit());
    QTRY_VERIFY2(hasFocusIn(mw.tabWidget()->currentWidget()), qPrintable(focusName()));
}

// B6: after Close Split, and after Move to Other View emptied pane 2, the
// status bar stayed blank although a document was current.
void TestUiSweep::statusBarFollowsTheEditorAfterUnsplit()
{
    for (const char *slot : {"closeSplit", "moveToOtherView"}) {
        regression::TempDir dir;
        MainWindow mw;
        QVERIFY(showActive(mw));
        QVERIFY(openSplitState(mw, dir));
        QVERIFY(QMetaObject::invokeMethod(&mw, slot, Qt::DirectConnection));
        QVERIFY(!mw.isSplit());
        Editor *current = mw.currentEditor();
        QVERIFY(current);
        const QString expected = QStringLiteral("Length : %1 ").arg(current->textLength());
        const QString shown = statusLabel(mw, QStringLiteral("Length :"));
        QVERIFY2(shown.startsWith(expected), qPrintable(QString("%1: '%2'").arg(slot, shown)));
        QTRY_VERIFY2(!secondPane(mw), "the closed pane was never deleted");
    }
}

// B7: File > Close All (menu and toolbar) left no tab at all, while the tab
// menu's Close All and closing the last tab leave one new Untitled tab, as
// Notepad++ does.
void TestUiSweep::fileCloseAllLeavesOneUntitledTab()
{
    regression::TempDir dir;
    const QString path = dir.filePath("a.txt");
    QVERIFY(regression::writeBytes(path, "text\n"));
    MainWindow mw;
    QVERIFY(showActive(mw));
    QVERIFY(mw.openFile(path));
    QAction *closeAll = menuAction(mw, QStringLiteral("File"), QStringLiteral("Close All"));
    QVERIFY(closeAll);
    closeAll->trigger();
    QCOMPARE(mw.tabWidget()->count(), 1);
    Editor *left = mw.currentEditor();
    QVERIFY(left);
    QVERIFY(left->document()->isUntitled());
    QVERIFY(left->isEmpty());
    QTRY_VERIFY2(hasFocusIn(left), qPrintable(focusName()));
}

// B15: a new split pane got about a tenth of the width, eliding its tab.
void TestUiSweep::newSplitPaneGetsHalfTheWindow()
{
    for (const char *slot : {"splitVertical", "splitHorizontal"}) {
        MainWindow mw;
        QVERIFY(showActive(mw));
        QVERIFY(QMetaObject::invokeMethod(&mw, slot, Qt::DirectConnection));
        QVERIFY(mw.isSplit());
        auto *splitter = qobject_cast<QSplitter *>(mw.tabWidget()->parentWidget());
        QVERIFY(splitter);
        QTRY_COMPARE(splitter->sizes().size(), 2);
        const QList<int> sizes = splitter->sizes();
        QVERIFY2(qAbs(sizes[0] - sizes[1]) <= 1,
                 qPrintable(QString("%1: %2 / %3").arg(slot).arg(sizes[0]).arg(sizes[1])));
    }
}

// B1 follow-up (Umar note 1): Close Split defers deleting the pane, so a
// split made before the event loop runs found three widgets in the splitter
// and the new pane got no width.
void TestUiSweep::splitRightAfterCloseSplitGetsHalfTheWindow()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    QVERIFY(openSplitState(mw, dir));
    QVERIFY(QMetaObject::invokeMethod(&mw, "closeSplit", Qt::DirectConnection));
    QVERIFY(QMetaObject::invokeMethod(&mw, "splitVertical", Qt::DirectConnection));
    auto *splitter = qobject_cast<QSplitter *>(mw.tabWidget()->parentWidget());
    QVERIFY(splitter);
    QList<int> visible;
    for (int i = 0; i < splitter->count(); ++i) {
        if (!splitter->widget(i)->isHidden()) visible << splitter->sizes().at(i);
    }
    QVERIFY2(splitter->count() == 2 && visible.size() == 2 && visible[0] > 0 && visible[1] > 0
                 && qAbs(visible[0] - visible[1]) <= 1,
             qPrintable(QString("%1 widgets, visible sizes %2 / %3").arg(splitter->count())
                            .arg(visible.value(0)).arg(visible.value(1))));
}

PRIMEEDIT_REGRESSION_MAIN(TestUiSweep)
