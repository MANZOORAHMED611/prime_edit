#ifndef MAINWINDOW_ACTIONS_H
#define MAINWINDOW_ACTIONS_H

#include <QList>

class QAction;

// The menu and toolbar actions whose state MainWindow changes after building
// them: enabled with the current editor (updateMenuState), with its undo,
// redo and selection (createEditor), or with the clipboard (syncPasteActions).
// MainWindow holds one by value; each action is owned by its menu or toolbar.
struct MainWindowActions {
    QAction *save = nullptr;
    QAction *saveAs = nullptr;
    QAction *saveAll = nullptr;
    QAction *close = nullptr;
    QAction *print = nullptr;
    QAction *undo = nullptr;
    QAction *redo = nullptr;
    QAction *cut = nullptr;
    QAction *copy = nullptr;
    QAction *paste = nullptr;
    QAction *toolbarPaste = nullptr;
    QAction *find = nullptr;
    QAction *replace = nullptr;
    QAction *zoomIn = nullptr;
    QAction *zoomOut = nullptr;
    QAction *wordWrap = nullptr;
    QAction *toggleBookmark = nullptr;
    QAction *nextBookmark = nullptr;
    QAction *prevBookmark = nullptr;
    QAction *clearBookmarks = nullptr;
    QAction *toggleComment = nullptr;
    QAction *duplicateLine = nullptr;
    QAction *deleteLine = nullptr;
    QAction *reopenEncoding = nullptr;

    // Enabled exactly when there is a current editor (updateMenuState).
    QList<QAction *> needingEditor() const
    {
        return {close, find, replace, zoomIn, zoomOut, toggleBookmark, nextBookmark,
                prevBookmark, clearBookmarks, toggleComment, duplicateLine, deleteLine};
    }
};

#endif // MAINWINDOW_ACTIONS_H
