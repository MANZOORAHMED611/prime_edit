#pragma once

// W2 suite (spec docs/superpowers/specs/2026-12-01-dead-code-wire-or-remove.md
// §3.2, §5): Notepad++ commands that existed only as stubs or unreachable code.
// C1 View > Show Wrap Symbol
// C2 View > Synchronize Vertical / Horizontal Scrolling
// C3 Edit > Begin/End Select
// C4 View > Fold / Unfold Current Level (Ctrl+Alt+F, Ctrl+Alt+Shift+F) and
//    Toggle Current Fold, on the enclosing block when the caret is in a body
// C5 File > Close Multiple Documents > Close All but This / to the Left / to
//    the Right, through the same path as the tab menu
// C6 Find References results in the Search Results panel
// C7 Preferences > New Document > Encoding applies to new untitled tabs
//
// Every case drives a real MainWindow offscreen. The binary is also the C3
// fake language server (test_c3_lsp_server.cpp): main() runs it for
// --fake-lsp-c3 <log> <modes>. Split across test_w2_npp_commands.cpp (C1-C5,
// C7) and test_w2_references.cpp (C6).

#include "support.h"

#include "editor_driver.h"
#include "ui/editor.h"
#include "ui/mainwindow.h"
#include "ui/tabwidget.h"

#include <QAction>
#include <QMenu>
#include <QMenuBar>
#include <QObject>

int runC3FakeServer(const QString &logPath, const QString &modes);

class TestW2NppCommands : public QObject
{
    Q_OBJECT

private slots:
    void cleanup();
    // test_w2_npp_commands.cpp
    void wrapSymbolAppliesToEveryEditor();
    void syncVerticalScrollMirrorsByLines();
    void syncHorizontalScrollMirrorsByPixels();
    void syncScrollNeedsASplit();
    void beginEndSelectSelectsFromAnchor();
    void beginEndSelectInAnotherTabStartsOver();
    void foldLevelShortcutsAreUnique();
    void foldCurrentLevelFoldsEnclosingBlock();
    void foldCurrentLevelOnHeaderFoldsThatBlock();
    void closeMultipleDocumentsMatchesTabMenu();
    void newDocumentTakesPreferredEncoding();
    // test_w2_references.cpp
    void findReferencesListsEveryLocation();
    void findReferencesWithNoneSaysSo();
    void findReferencesNeverReadsNonRegularFiles();
};

namespace w2 {

// Shows the window at a fixed size and waits until it is active.
inline bool showActive(MainWindow &mw)
{
    mw.resize(1200, 800);
    mw.show();
    mw.activateWindow();
    return QTest::qWaitForWindowActive(&mw);
}

// The top-level menu titled title (without '&'), or null.
inline QMenu *topMenu(MainWindow &mw, const QString &title)
{
    for (QAction *top : mw.menuBar()->actions()) {
        if (top->menu() && top->text().remove(QLatin1Char('&')) == title)
            return top->menu();
    }
    return nullptr;
}

// The item of menu, or of one of its submenus, whose text (without '&') is
// text; null when there is none.
inline QAction *menuItem(QMenu *menu, const QString &text)
{
    for (QAction *a : menu ? menu->actions() : QList<QAction *>()) {
        if (a->text().remove(QLatin1Char('&')) == text)
            return a;
        if (QAction *inner = a->menu() ? menuItem(a->menu(), text) : nullptr)
            return inner;
    }
    return nullptr;
}

inline QAction *viewItem(MainWindow &mw, const QString &text)
{
    return menuItem(topMenu(mw, QStringLiteral("View")), text);
}

inline TabWidget *secondPane(MainWindow &mw)
{
    for (TabWidget *tw : mw.findChildren<TabWidget *>()) {
        if (tw != mw.tabWidget())
            return tw;
    }
    return nullptr;
}

inline Editor *openWith(MainWindow &mw, const regression::TempDir &dir, const QString &name,
                        const QByteArray &bytes)
{
    const QString path = dir.filePath(name);
    return regression::writeBytes(path, bytes) ? mw.openFile(path) : nullptr;
}

}  // namespace w2
