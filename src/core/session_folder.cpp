// The folder pane's session key (spec 2026-12-02-folder-pane.md §3.5):
//   "folderPane": {"root": "/abs/clean/path", "visible": true}
// Written whenever a root is set, omitted otherwise. 1.1.7 ignores the key and
// drops it on its next save; the format version is unchanged.
#include "session.h"
#include "ui/mainwindow.h"

#include <QAction>
#include <QDir>
#include <QDockWidget>
#include <QFileInfo>

// visible is the user's intent, View > Folder Pane checked. The dock's own
// visibility is false before the window is shown and for a covered dock, so
// it would make idle autosave ticks rewrite the file.
void Session::folderPaneToJson(MainWindow *window, QJsonObject *json)
{
    const QString root = window->folderRoot();
    if (root.isEmpty()) {
        return;
    }
    (*json)["folderPane"] = QJsonObject{{"root", root},
                                        {"visible", window->folderPaneAction()->isChecked()}};
}

// Runs only from jsonToWindow, so it follows the "restore session" preference
// like files and geometry. A session without the key (1.1.7, or a named one
// saved with no folder) leaves the current folder as it is. A root that is not
// an absolute path is ignored. A folder missing now (a drive not mounted yet)
// is kept with the pane hidden, so the key is written back unchanged.
void Session::jsonToFolderPane(const QJsonObject &json, MainWindow *window)
{
    const QJsonObject pane = json.value("folderPane").toObject();
    const QJsonValue rootValue = pane.value("root");
    if (!rootValue.isString()) {
        return;
    }
    const QString root = QDir::cleanPath(rootValue.toString());
    if (root.isEmpty() || !QDir::isAbsolutePath(root)) {
        return;
    }
    const bool visible = pane.value("visible").toBool();
    const bool show = visible && QFileInfo(root).isDir();
    window->setFolderRoot(root, show);
    window->folderPaneAction()->setChecked(visible);
    // A named session loaded into a window whose pane is showing: hide it when
    // the key says so, or when its folder is missing. hide() sends no close
    // event, so the dock's close watcher leaves the action as set above. At
    // startup the dock is still hidden and this changes nothing.
    if (!show) {
        if (auto *dock = window->findChild<QDockWidget *>(QStringLiteral("folderPaneDock"))) {
            dock->hide();
        }
    }
}
