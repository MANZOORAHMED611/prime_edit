#pragma once

// S3 suite (spec 2026-11-28-scintilla-migration 3.8.1, 5.5). The suite's
// binary is also its own fake LSP server: main() calls this when it is run as
// test_s3_lsp --fake-lsp <log file> <textDocumentSync as JSON, or "absent">.
// Split from test_s3_lsp.cpp to keep each file under 500 lines.

#include <QByteArray>
#include <QString>

int runFakeServer(const QString &logPath, const QByteArray &sync);
