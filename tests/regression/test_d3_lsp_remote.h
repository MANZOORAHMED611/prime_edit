#pragma once

// D3 suite: language servers, remote editing and single instance (Batch D).
// 1. Servers that can run project code (rust-analyzer's build scripts and
//    proc macros, gopls's go commands, pylsp's project interpreter and
//    plugins, tsserver from node_modules) started on any file with no
//    consent. They now ask once per project root; trust is remembered in
//    QSettings (lsp/trustedProjectRoots), a decline for the session.
// 2. Changing the language from the Language menu left the document open on
//    the old language's server and never told the new one.
// 3. ".h" was detected as C, so header edits never reached the C++ server.
//    Notepad++'s langs.xml maps h, hh, hpp and hxx to C++ and c, lex to C.
// 4. workspace/applyEdit was answered -32601. It is applied through the
//    Rename Symbol path (same checks, all-or-nothing) and answered
//    {applied, failureReason}.
// 5. Remote upload was `cat > path`: a dropped connection left the remote
//    file truncated. It now lands in a temp file, its byte count is checked,
//    and only then is the target rewritten in place.
// 6. Single instance was silently off when the socket path passed the
//    108-byte sun_path limit, and a busy first instance made the second
//    launch say "not responding" although its request may still open.
//
// The binary is also the C3 fake language server (test_c3_lsp_server.cpp):
// main() runs it for --fake-lsp-c3 <log> <modes>. No real host or server is
// ever contacted. Split across test_d3_lsp_remote.cpp (LSP),
// test_d3_remote.cpp (upload) and test_d3_instance.cpp (single instance).

#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QPair>
#include <QString>

int runC3FakeServer(const QString &logPath, const QString &modes);

class TestD3LspRemote : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanup();
    // test_d3_lsp_remote.cpp
    void codeRunningServerWaitsForConsent();
    void trustIsAskedOncePerRootAndRemembered();
    void serverRootIsTheTrustedRoot();
    void homeIsNeverTheProjectRoot();
    void languageMenuMovesDocumentToTheNewServer();
    void headersAreCpp_data();
    void headersAreCpp();
    void headerReachesTheCppServer();
    void serverApplyEditIsApplied();
    void serverApplyEditIsRefusedAllOrNothing_data();
    void serverApplyEditIsRefusedAllOrNothing();
    // test_d3_remote.cpp
    void droppedUploadLeavesRemoteFileIntact_data();
    void droppedUploadLeavesRemoteFileIntact();
    void uploadKeepsModeInodeAndLinks();
    void uploadOfNewFileGetsDefaultMode();
    void uploadIntoReadOnlyDirectoryUsesTmpdir();
    // test_d3_instance.cpp
    void longSocketPathFallsBackToShortPrivateDir();
    void unsafeFallbackDirIsRefused();
    void forwardFindsHolderInLaterRandomisedDir();
    void unansweredForwardSaysFilesMayStillOpen();
    void unreachableHolderSaysFilesWereNotOpened();
};

namespace d3 {
// Every logged message of one method; empty method: the client's replies.
QList<QJsonObject> logged(const QString &logPath, const QString &method);
// The fake as the server for each language in modes (language -> modes),
// each logging to logDir/<language>.log.
bool configureServers(const QString &logDir, const QList<QPair<QString, QString>> &languages);
}  // namespace d3
