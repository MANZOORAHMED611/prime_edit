#pragma once

// Shared fixture for the Phase 1 regression suites (tests/regression).
// Every suite uses PRIMEEDIT_REGRESSION_MAIN so isolateFromUserData() runs
// after QApplication exists and before any app code can touch the profile.

#include "test_isolation.h"

#include <QApplication>
#include <QByteArray>
#include <QFile>
#include <QString>
#include <QTemporaryDir>
#include <QtTest>

namespace regression {

// A scratch directory that is removed when the fixture goes out of scope.
// Suites create every fixture file in one of these, never in the source tree.
class TempDir
{
public:
    TempDir() : m_dir(QDir::tempPath() + QStringLiteral("/primeedit-regression-XXXXXX")) {}

    bool isValid() const { return m_dir.isValid(); }
    QString path() const { return m_dir.path(); }
    QString filePath(const QString &name) const { return m_dir.filePath(name); }

private:
    QTemporaryDir m_dir;
};

// Writes bytes exactly as given (no text mode, no newline translation).
inline bool writeBytes(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    return file.write(bytes) == bytes.size() && file.flush();
}

// Reads a file's exact bytes. Returns a null QByteArray if it cannot be opened,
// so a missing file never compares equal to an empty one.
inline QByteArray readBytes(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return QByteArray();
    QByteArray bytes = file.readAll();
    if (bytes.isNull())
        bytes = QByteArray("");
    return bytes;
}

} // namespace regression

// Exit 0 when every test passed, 1 otherwise.
#define PRIMEEDIT_REGRESSION_MAIN(TestClass)                           \
    int main(int argc, char *argv[])                                   \
    {                                                                  \
        QApplication app(argc, argv);                                  \
        isolateFromUserData();                                         \
        TestClass tc;                                                  \
        return QTest::qExec(&tc, argc, argv) == 0 ? 0 : 1;             \
    }
