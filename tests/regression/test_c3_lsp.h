#pragma once

// C3 suite: LSP client bugs found by QA on 1.1.1. The suite's binary is also
// its own fake language server (test_c3_lsp_server.cpp): main() calls
// runC3FakeServer when run as test_c3_lsp --fake-lsp-c3 <log file> <modes>.
// <modes> is a comma-separated list:
//   server-requests  before answering hover, send the client four requests,
//                    the first with the hover's own id; then answer "REAL HOVER"
//   save-text        textDocumentSync.save = {includeText: true}
//   save-plain       textDocumentSync.save = {includeText: false}
//                    (neither: the save member is absent)
//   rename=<file>    answer textDocument/rename with the JSON in <file>
//   rename-slow      wait 800 ms before that answer
//   apply-edit=<file>  before answering hover, send workspace/applyEdit (id
//                    "apply-1") with the WorkspaceEdit in <file> (D3 suite)
//   rename-error     answer rename with error -32803 "Cannot rename here"
//   diagnose         on didOpen, publish one error at 0:0-0:3 for the URI it got
//   exit-after-init  exit right after answering initialize
//   deaf             answer initialize without reading it, then never read
// Every message received is logged, one JSON object per line.
//
// Split across test_c3_lsp.cpp (client and manager), test_c3_lsp_window.cpp
// and test_c3_lsp_gate.cpp (through MainWindow, fixture in
// test_c3_lsp_project.h) and test_c3_lsp_server.cpp to keep each under 500
// lines.

#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QString>

int runC3FakeServer(const QString &logPath, const QString &modes);

// Every logged message of one method; an empty method gives the client's
// replies (messages with an id and no method).
QList<QJsonObject> c3Logged(const QString &logPath, const QString &method);
// Points LSPManager's user config (in the suite's scratch profile) at the fake
// for C++ with these modes.
bool c3ConfigureCppServer(const QString &logPath, const QString &modes);

class TestC3Lsp : public QObject
{
    Q_OBJECT

private slots:
    void cleanup();
    // test_c3_lsp.cpp
    void serverRequestsAreAnsweredNotTakenAsReplies();
    void writesNeverBlockOnADeafServer();
    void deafServerIsDisconnectedPastTheCap();
    void readingServerSurvivesABurstOverTheCap();
    void restartingAStoppedServerFreesTheOldClient();
    // test_c3_lsp_window.cpp
    void renameAppliesWorkspaceEdit_data();
    void renameAppliesWorkspaceEdit();
    void renameRefusesReadOnlyDocument();
    void renameRefusesUnsafeEdits_data();
    void renameRefusesUnsafeEdits();
    void didSaveAndDidCloseAreSent_data();
    void didSaveAndDidCloseAreSent();
    void saveAsReopensUnderTheNewUri();
    void fileUrisArePercentEncoded();
    // test_c3_lsp_gate.cpp: output gate round 1
    void renameRefusesTextTypedDuringTheRequest();
    void renameMergesOneFileSpelledTwice_data();
    void renameMergesOneFileSpelledTwice();
    void staleCheckMatchesAnotherEncodingOfThePath();
    void renameErrorIsShown();
    void refusedRenameOpensNoTab();
    void restartedServerGetsTheOpenDocuments();
    // test_c3_lsp_gate.cpp: output gate round 2
    void renameRefusesHeaderTypedDuringTheRequest();
    void typingInAnotherDocumentDoesNotBlockRename();
    void overlappingRenamesKeepTheirOwnSnapshot();
    // output gate round 3
    void renameSnapshotFreedWhenServerGoes_data();
    void renameSnapshotFreedWhenServerGoes();
};
