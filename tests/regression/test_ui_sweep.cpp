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

PRIMEEDIT_REGRESSION_MAIN(TestUiSweep)
