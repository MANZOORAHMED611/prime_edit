#pragma once

// E2 suite (Batch E, second QA pass on 1.1.6): LSP bugs. The suite's binary
// is also its own fake language server (test_e2_lsp_server.cpp): main() calls
// runE2FakeServer when run as test_e2_lsp --fake-lsp-e2 <log file> <mode>.
// <mode> is one of:
//   ok             answer initialize and shutdown, exit on exit
//   initerror      answer initialize with error -32603 "boom", keep reading
//   exitinit       exit with code 3 on initialize, without answering
//   noshutdown     never answer shutdown, never exit (until killed)
//   stderrflood=N  write N MiB to stderr before answering initialize
// Every method received is logged, one per line.
//
// Split across test_e2_lsp.cpp (client and manager), test_e2_lsp_window.cpp
// (through MainWindow) and test_e2_lsp_server.cpp to keep each under 500 lines.

#include <QObject>
#include <QString>
#include <QStringList>

int runE2FakeServer(const QString &logPath, const QString &mode);

// The fake's arguments for this log and mode.
QStringList e2ServerArgs(const QString &logPath, const QString &mode);
// Points LSPManager's user config (in the suite's scratch profile) at this
// command for each language.
bool e2ConfigureServers(const QStringList &languages, const QString &command, const QStringList &args);

class TestE2Lsp : public QObject
{
    Q_OBJECT

private slots:
    void cleanup();
    // test_e2_lsp.cpp
    void initializeErrorIsReportedAndNothingMoreIsSent();
    void serverExitingDuringInitializeIsReported();
    void unresponsiveServersShareOneExitDeadline();
    void stderrFloodDoesNotGrowMemory();
    // test_e2_lsp_window.cpp
    void activeEditorDoesNotDangleAfterPane2Close();
    void languageToggleDoesNotPileUpResultHandlers();
    void initFailureIsShownOncePerCommand();
    void initFailureDoesNotReplaceAQuestion();
};
