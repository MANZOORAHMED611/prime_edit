#pragma once

// S3 suite (spec 2026-11-28-scintilla-migration 3.8.1, 5.5). The suite's
// binary is also its own fake LSP server: main() calls this when it is run as
// test_s3_lsp --fake-lsp <log file> <textDocumentSync as JSON, or "absent">.
// Split across test_s3_lsp.cpp, test_s3_lsp_server.cpp (the fake server) and
// test_s3_lsp_project.cpp (servers start only inside a project) to keep each
// file under 500 lines.

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QString>

int runFakeServer(const QString &logPath, const QByteArray &sync);

// test_s3_lsp_project.cpp: every message of one method the fake logged.
QList<QJsonObject> loggedMessages(const QString &logPath, const QString &method);
// test_s3_lsp_project.cpp: points LSPManager's user config (in the suite's
// scratch profile) at the fake, one server process for C++ and another for Python.
// D3: the Python server asks before it starts; this answers yes for root.
void trustProjectRoot(const QString &root);
bool configureFakeServers(const QString &cppLog, const QString &pythonLog);

class TestS3Lsp : public QObject
{
    Q_OBJECT

private slots:
    // test_s3_lsp.cpp: incremental sync and the bridge
    void trackerRecordsUtf16Ranges();
    void shadowReplayThirtyEdits();
    void didChangeParamsShape();
    void syncKindParsing();
    void fullAndNoneSync();
    void flushBeforeCompletionRequest();
    void largeFileGetsNoTracker();
    void bridgeFlushesEveryDocumentAndGoesToDefinition();
    void hoverAndCompletionShowOnlyInCurrentEditor();
    // test_s3_lsp_project.cpp: owner decision 2026-11-29
    void cppServerStartsOnlyInsideProject_data();
    void cppServerStartsOnlyInsideProject();
    void serverWithoutMarkersStartsAnywhere();
};
