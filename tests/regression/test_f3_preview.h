// F3 folder pane preview tabs and reveal (spec 2026-12-02-folder-pane.md §3.3,
// §3.4; tests T3 and T4; contracts C2, C3, C7, C8). Shared helpers.
// test_f3_preview.cpp: the click rules, focus and pins.
// test_f3_preview_panes.cpp: split panes, failure, recent files, rapid clicks.
// test_f3_preview_reveal.cpp: reveal (T4), the italic title, the dock fix.
// test_f3_preview_follow.cpp: when the reveal stops following (T4).
#pragma once

#include "support.h"

#include "core/document.h"
#include "core/documentmanager.h"
#include "ui/editor.h"
#include "ui/fileexplorer.h"
#include "ui/mainwindow.h"
#include "ui/notificationbar.h"
#include "ui/tabwidget.h"

#include <QApplication>
#include <QDialog>
#include <QDir>
#include <QDockWidget>
#include <QFileSystemModel>
#include <QLabel>
#include <QTimer>
#include <QTreeView>

namespace f3 {

// Rejects every modal and records its class: a single click never shows a
// save prompt or any other dialog (C8). Without it a stray box would block
// the suite until ctest's timeout.
class ModalGuard
{
public:
    ModalGuard()
    {
        QObject::connect(&m_timer, &QTimer::timeout, [this]() {
            QWidget *modal = QApplication::activeModalWidget();
            if (!modal) return;
            seen << QString::fromLatin1(modal->metaObject()->className());
            if (auto *dialog = qobject_cast<QDialog *>(modal)) dialog->reject();
            else modal->close();
        });
        m_timer.start(20);
    }
    QStringList seen;

private:
    QTimer m_timer;
};

inline QDockWidget *folderDock(MainWindow &mw)
{
    return mw.findChild<QDockWidget *>(QStringLiteral("folderPaneDock"));
}

inline FileExplorer *explorerOf(MainWindow &mw)
{
    QDockWidget *dock = folderDock(mw);
    return dock ? qobject_cast<FileExplorer *>(dock->widget()) : nullptr;
}

inline QTreeView *treeOf(MainWindow &mw)
{
    FileExplorer *explorer = explorerOf(mw);
    return explorer ? explorer->findChild<QTreeView *>() : nullptr;
}

inline QFileSystemModel *modelOf(MainWindow &mw)
{
    QTreeView *tree = treeOf(mw);
    return tree ? qobject_cast<QFileSystemModel *>(tree->model()) : nullptr;
}

// The pane-2 tab widget: the TabWidget child that is not tabWidget().
inline TabWidget *secondPane(MainWindow &mw)
{
    for (TabWidget *tw : mw.findChildren<TabWidget *>()) {
        if (tw != mw.tabWidget()) return tw;
    }
    return nullptr;
}

inline QString pathOf(QWidget *widget)
{
    auto *editor = qobject_cast<Editor *>(widget);
    return editor && editor->document() ? editor->document()->filePath() : QString();
}

// The file paths of every tab in a pane (an untitled tab gives "").
inline QStringList tabPaths(TabWidget *pane)
{
    QStringList paths;
    for (int i = 0; pane && i < pane->count(); ++i) paths << pathOf(pane->widget(i));
    return paths;
}

inline TabBar *barOf(TabWidget *pane)
{
    return static_cast<TabBar *>(pane->tabBar());
}

// The indexes of a pane's preview tabs, by the editor flag; the tab bar's
// italic hook must agree with it.
inline QList<int> previewIndexes(TabWidget *pane)
{
    QList<int> indexes;
    for (int i = 0; pane && i < pane->count(); ++i) {
        auto *editor = qobject_cast<Editor *>(pane->widget(i));
        if (editor && editor->isPreviewTab()) indexes << i;
    }
    return indexes;
}

inline Editor *editorFor(MainWindow &mw, const QString &path)
{
    for (Editor *editor : mw.allEditors()) {
        if (editor->document() && editor->document()->filePath() == path) return editor;
    }
    return nullptr;
}

inline QString notificationText(MainWindow &mw)
{
    auto *bar = mw.findChild<NotificationBar *>();
    if (!bar || !bar->isVisible()) return QString();
    QStringList parts;
    for (QLabel *label : bar->findChildren<QLabel *>()) parts << label->text();
    return parts.join(QLatin1Char(' '));
}

inline bool makeFile(const QString &path, const QByteArray &bytes = QByteArray("text\n"))
{
    return QDir().mkpath(QFileInfo(path).absolutePath()) && regression::writeBytes(path, bytes);
}

inline bool showActive(QWidget &w)
{
    w.show();
    w.activateWindow();
    return QTest::qWaitForWindowActive(&w);
}

// The row of path, scrolled into view once the model has listed it.
inline QRect rowRect(MainWindow &mw, const QString &path)
{
    QTreeView *tree = treeOf(mw);
    const QModelIndex index = modelOf(mw)->index(path);
    if (!index.isValid()) return QRect();
    tree->scrollTo(index);
    return tree->visualRect(index);
}

// A real mouse click on the row of path, as a user makes it.
inline bool clickRow(MainWindow &mw, const QString &path)
{
    QRect rect;
    if (!QTest::qWaitFor([&]() { return (rect = rowRect(mw, path)).isValid(); }, 5000)) return false;
    QTest::mouseClick(treeOf(mw)->viewport(), Qt::LeftButton, {}, rect.center());
    return true;
}

// What a real double-click delivers: press, release, double-click, release.
inline bool doubleClickRow(MainWindow &mw, const QString &path)
{
    QRect rect;
    if (!QTest::qWaitFor([&]() { return (rect = rowRect(mw, path)).isValid(); }, 5000)) return false;
    QWidget *viewport = treeOf(mw)->viewport();
    QTest::mouseClick(viewport, Qt::LeftButton, {}, rect.center());
    QTest::mouseDClick(viewport, Qt::LeftButton, {}, rect.center());
    QTest::mouseRelease(viewport, Qt::LeftButton, {}, rect.center());
    return true;
}

// A window showing root in the folder pane, active, with the tree listed.
inline bool openOn(MainWindow &mw, const QString &root)
{
    if (!explorerOf(mw) || !showActive(mw)) return false;
    mw.setFolderRoot(root, true);
    return QTest::qWaitFor([&]() { return modelOf(mw)->rowCount(treeOf(mw)->rootIndex()) > 0; }, 5000);
}

} // namespace f3

class TestF3Preview : public QObject
{
    Q_OBJECT

private slots:
    void cleanup();
    // T3, the click rules (test_f3_preview.cpp)
    void clickThenClickReplacesAtTheSameIndex();
    void doubleClickPinsAndFocusesTheEditor();
    void singleClickKeepsFocusInTheTree();
    void arrowKeysOpenNothingAndReturnPins();
    void clickingAnOpenFileActivatesIt();
    void fileOpenOfThePreviewPathPins();
    void savePins();
    void eolConversionPins();
    void typingPinsAndTheNextClickOpensASecondTab();
    void tabDoubleClickPins();
    // T3, panes, failure, recent files, rapid clicks (test_f3_preview_panes.cpp)
    void splitPaneTwoWithOnlyAPreviewKeepsThePane();
    void paneOneWithOnlyAPreviewGetsNoUntitled();
    void failedOpenLeavesThePreviewAndNotifies();
    void unsplitLeavesAtMostOnePreview();
    void moveToOtherViewPins();
    void previewSkipsOpenRecentAndPinningRecords();
    void fiveRapidClicksLeaveOnePreview();
    void clicksDuringAnOpenAreCoalesced();
    void previewPinnedDuringTheOpenIsKept();
    // T4, reveal; the italic title; Umar R-m1 (test_f3_preview_reveal.cpp)
    void revealScrollsADeepFileIntoView();
    void revealOutsideTheRootChangesNothing();
    void revealOfAFilteredFileChangesNothing();
    // T4, when the reveal stops following (test_f3_preview_follow.cpp)
    void revealStopsWhenTheUserExpandsAFolder();
    void revealStopsOnCollapseAll();
    void revealStopsOnSelectionChangeOrScroll();
    void previewTitleIsItalicAndTooltipSaysPreview();
    void viewFolderPaneHidesADockTabifiedBehindTheOutline();
    void viewFolderPaneHidesADockInAWindowNotYetShown();
    void selectedRowIsOneColourInBothThemes();
};
