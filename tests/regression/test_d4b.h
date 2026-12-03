// D4b characterization suites: snapshots of the observable output of the code
// the D4 refactor moves (language mappings, built-in themes, SearchEngine,
// session files), recorded from master before the refactor began. The
// expected files under data/d4/ are never regenerated after that.
#pragma once

#include "support.h"

#include <QDir>
#include <QFile>
#include <QStringList>

namespace d4b {

// Compares a dump with data/d4/<name>. On a mismatch the actual dump is written
// to the suite's scratch TMPDIR, and the message names the first line that
// differs, so a failure says what changed rather than only that something did.
inline bool matchesSnapshot(const QString &actual, const QString &name, QString *message)
{
    const QString expectedPath = QFINDTESTDATA(QStringLiteral("data/d4/") + name);
    const QByteArray expectedBytes = regression::readBytes(expectedPath);
    if (!expectedBytes.isNull() && QString::fromUtf8(expectedBytes) == actual)
        return true;
    regression::writeBytes(QDir::tempPath() + QLatin1Char('/') + name, actual.toUtf8());
    if (expectedBytes.isNull()) {
        *message = QStringLiteral("no snapshot data/d4/%1").arg(name);
        return false;
    }
    const QStringList want = QString::fromUtf8(expectedBytes).split(QLatin1Char('\n'));
    const QStringList got = actual.split(QLatin1Char('\n'));
    int line = 0;
    while (line < want.size() && line < got.size() && want.at(line) == got.at(line))
        ++line;
    *message = QStringLiteral("%1 differs at line %2: expected \"%3\", got \"%4\"")
                   .arg(name)
                   .arg(line + 1)
                   .arg(want.value(line, QStringLiteral("<end>")), got.value(line, QStringLiteral("<end>")));
    return false;
}

} // namespace d4b

#define D4B_COMPARE_SNAPSHOT(actual, name)                         \
    do {                                                           \
        QString d4bMessage;                                        \
        QVERIFY2(d4b::matchesSnapshot((actual), (name), &d4bMessage), \
                 qPrintable(d4bMessage));                          \
    } while (false)
