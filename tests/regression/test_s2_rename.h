#pragma once

// T3 (spec 2026-12-02-folder-pane-stage2, §3.3, §3.4; C2, C4): Rename in the
// folder pane and every open document under the item. Split in two files
// sharing this header (500-line limit): test_s2_rename.cpp (tabs, path-keyed
// state, session) and test_s2_rename_lsp.cpp (language and the single LSP
// reopen, through the E2 fake language server, test_e2_lsp_server.cpp).

#include "test_s2_ui.h"

#include <QObject>

namespace s2rename {

// Renames path to newName through the pane's menu and its name dialog.
inline bool renameVia(MainWindow &mw, s2ui::UiScript &script, const QString &path, const QString &newName)
{
    return s2ui::runEntry(mw, script, path, QStringLiteral("fileOpRename"), {s2ui::answerName(newName)});
}

} // namespace s2rename

// The E2 fake server (test_e2_lsp_server.cpp).
int runE2FakeServer(const QString &logPath, const QString &mode);
QStringList e2ServerArgs(const QString &logPath, const QString &mode);

class TestS2Rename : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanup();
    // test_s2_rename.cpp
    void closedFile();
    void openCleanFileKeepsItsTab();
    void openModifiedFileKeepsTextUndoAndCursor();
    void folderWithTwoOpenFiles();
    void fileOpenedThroughASymlinkedFolder();
    void pendingReloadMovesToTheNewPath();
    void shownReloadBarFollowsTheNewPath();
    void renameRightAfterSaveShowsNoReloadBar();
    void recentFilesEntryReplacedInPlace();
    void sessionNamesTheNewPathAtOnce();
    void previewTabStaysAPreview();
    void documentsInBothPanesUpdate();
    void refusalLeavesEveryTabUnchanged();
    // test_s2_rename_lsp.cpp
    void extensionChangeRedetectsAndReopensOnce();
    void nameOnlyChangeKeepsLanguageAndReopensOnce();
};
