// T7 (spec 2026-12-02-folder-pane-stage2, C1, R1-11): nothing in the folder
// pane's file-operation code deletes or replaces a user's file. The sources
// are read with comments stripped and searched for every deleting, replacing
// or truncating call. Exactly two calls are permitted, both in fileops.cpp and
// each marked on its own line with the tag below: the renameat2 call with
// RENAME_NOREPLACE, and the removal of the stray .trashinfo (spec 3.5 step 5).
#include "support.h"

#include <QRegularExpression>

#ifndef PRIMEEDIT_SOURCE_DIR
#error "PRIMEEDIT_SOURCE_DIR must name the source tree"
#endif

namespace {

const QString kTag = QStringLiteral("C1-PERMITTED");

const QStringList &forbiddenPatterns()
{
    static const QStringList patterns = {
        QStringLiteral("remove\\("), QStringLiteral("removeRecursively"), QStringLiteral("rmdir"),
        QStringLiteral("rmpath"), QStringLiteral("unlink"), QStringLiteral("std::filesystem::remove"),
        QStringLiteral("rename\\("), QStringLiteral("QFile::rename"), QStringLiteral("RENAME_EXCHANGE"),
        QStringLiteral("O_TRUNC"),
        // Beyond the spec's list: the other rename system calls.
        QStringLiteral("\\brenameat\\b"), QStringLiteral("SYS_rename(?!at2)"),
    };
    return patterns;
}

// Blanks comments, keeping every newline so line numbers survive. String and
// character literals are kept (a "//" inside one is not a comment).
QString stripComments(const QString &src)
{
    enum State { Code, Line, Block, Str, Chr } state = Code;
    QString out;
    out.reserve(src.size());
    for (int i = 0; i < src.size(); ++i) {
        const QChar c = src.at(i);
        const QChar next = i + 1 < src.size() ? src.at(i + 1) : QChar();
        switch (state) {
        case Code:
            if (c == QLatin1Char('/') && next == QLatin1Char('/')) { state = Line; ++i; out += QLatin1String("  "); continue; }
            if (c == QLatin1Char('/') && next == QLatin1Char('*')) { state = Block; ++i; out += QLatin1String("  "); continue; }
            if (c == QLatin1Char('"')) state = Str;
            else if (c == QLatin1Char('\'')) state = Chr;
            out += c;
            continue;
        case Line:
            if (c == QLatin1Char('\n')) { state = Code; out += c; } else { out += QLatin1Char(' '); }
            continue;
        case Block:
            if (c == QLatin1Char('*') && next == QLatin1Char('/')) { state = Code; ++i; out += QLatin1String("  "); continue; }
            out += c == QLatin1Char('\n') ? c : QLatin1Char(' ');
            continue;
        case Str:
        case Chr:
            out += c;
            if (c == QLatin1Char('\\') && i + 1 < src.size()) { out += next; ++i; continue; }
            if (c == (state == Str ? QLatin1Char('"') : QLatin1Char('\''))) state = Code;
            continue;
        }
    }
    return out;
}

struct Hit {
    int line;
    bool tagged;
    QString code;
    QStringList patterns;
};

// Each line whose code matches a pattern, plus each tagged line.
QList<Hit> scan(const QString &src)
{
    const QStringList raw = src.split(QLatin1Char('\n'));
    const QStringList code = stripComments(src).split(QLatin1Char('\n'));
    QList<Hit> hits;
    for (int i = 0; i < code.size(); ++i) {
        Hit hit{i + 1, raw.at(i).contains(kTag), code.at(i).trimmed(), {}};
        for (const QString &pattern : forbiddenPatterns()) {
            if (QRegularExpression(pattern).match(code.at(i)).hasMatch())
                hit.patterns << pattern;
        }
        if (hit.tagged || !hit.patterns.isEmpty())
            hits << hit;
    }
    return hits;
}

QString readSource(const QString &relative, bool *exists)
{
    QFile file(QStringLiteral(PRIMEEDIT_SOURCE_DIR "/") + relative);
    *exists = file.open(QIODevice::ReadOnly);
    return *exists ? QString::fromUtf8(file.readAll()) : QString();
}

} // namespace

class TestS2NoPermanentDelete : public QObject
{
    Q_OBJECT

private slots:
    void stripperIgnoresCommentsOnly();
    void scannerFindsEveryPattern();
    void fileOpsHasOnlyThePermittedCalls();
    void uiFilesHaveNoDeletingCall_data();
    void uiFilesHaveNoDeletingCall();
};

void TestS2NoPermanentDelete::stripperIgnoresCommentsOnly()
{
    const QString src = QStringLiteral("a(); // remove(x)\n/* unlink(\n rmdir */ b();\n"
                                       "c(\"// not a comment\"); QFile::remove(p);\n");
    const QList<Hit> hits = scan(src);
    QCOMPARE(hits.size(), 1);
    QCOMPARE(hits.first().line, 4);
    QVERIFY(hits.first().patterns.contains(QStringLiteral("remove\\(")));
}

void TestS2NoPermanentDelete::scannerFindsEveryPattern()
{
    const QStringList calls = {
        QStringLiteral("QFile::remove(p);"), QStringLiteral("f.remove();"),
        QStringLiteral("QDir(p).removeRecursively();"), QStringLiteral("::rmdir(p);"),
        QStringLiteral("QDir().rmpath(p);"), QStringLiteral("::unlink(p);"),
        QStringLiteral("unlinkat(fd, p, 0);"), QStringLiteral("std::filesystem::remove_all(p);"),
        QStringLiteral("::rename(a, b);"), QStringLiteral("QFile::rename(a, b);"),
        QStringLiteral("f.rename(b);"), QStringLiteral("flags = RENAME_EXCHANGE;"),
        QStringLiteral("open(p, O_WRONLY | O_TRUNC);"), QStringLiteral("renameat(a, b, c, d);"),
        QStringLiteral("syscall(SYS_rename, a, b);"),
    };
    for (const QString &call : calls)
        QVERIFY2(!scan(call).isEmpty(), qPrintable(call));
    QVERIFY(scan(QStringLiteral("syscall(SYS_renameat2, a, b, c, d, RENAME_NOREPLACE);")).isEmpty());
}

void TestS2NoPermanentDelete::fileOpsHasOnlyThePermittedCalls()
{
    bool exists = false;
    const QString src = readSource(QStringLiteral("src/core/fileops.cpp"), &exists);
    QVERIFY2(exists, "src/core/fileops.cpp is missing");
    int renames = 0;
    int removals = 0;
    for (const Hit &hit : scan(src)) {
        const QString where = QStringLiteral("fileops.cpp:%1: %2").arg(hit.line).arg(hit.code);
        QVERIFY2(hit.tagged, qPrintable(QStringLiteral("forbidden call: ") + where));
        if (hit.code.contains(QLatin1String("SYS_renameat2"))) {
            QVERIFY2(hit.code.contains(QLatin1String("RENAME_NOREPLACE")) && hit.patterns.isEmpty(),
                     qPrintable(where));
            ++renames;
        } else {
            QVERIFY2(hit.patterns == QStringList{QStringLiteral("remove\\(")}
                         && hit.code.contains(QLatin1String("QFile::remove(")),
                     qPrintable(QStringLiteral("tag on an unexpected call: ") + where));
            ++removals;
        }
    }
    QCOMPARE(renames, 1);
    QCOMPARE(removals, 1);
    // No renameat2 call outside the tagged line.
    QCOMPARE(stripComments(src).count(QStringLiteral("renameat2")), 1);
}

void TestS2NoPermanentDelete::uiFilesHaveNoDeletingCall_data()
{
    QTest::addColumn<QString>("relative");
    QTest::addColumn<bool>("required");
    QTest::newRow("fileexplorer") << QStringLiteral("src/ui/fileexplorer.cpp") << true;
    // The UI task (S2): the pane's menu and the window's operations (G-3:
    // required, never skipped).
    QTest::newRow("fileexplorer_menu") << QStringLiteral("src/ui/fileexplorer_menu.cpp") << true;
    QTest::newRow("mainwindow_fileops") << QStringLiteral("src/ui/mainwindow_fileops.cpp") << true;
    QTest::newRow("mainwindow_missing") << QStringLiteral("src/ui/mainwindow_missing.cpp") << true;
}

// No permitted call lives here: any hit, tagged or not, fails.
void TestS2NoPermanentDelete::uiFilesHaveNoDeletingCall()
{
    QFETCH(QString, relative);
    QFETCH(bool, required);
    bool exists = false;
    const QString src = readSource(relative, &exists);
    if (!exists) {
        QVERIFY2(!required, qPrintable(relative + QStringLiteral(" is missing")));
        QSKIP("not present on this branch");
    }
    for (const Hit &hit : scan(src)) {
        QFAIL(qPrintable(QStringLiteral("%1:%2: %3").arg(relative).arg(hit.line).arg(hit.code)));
    }
}

PRIMEEDIT_REGRESSION_MAIN(TestS2NoPermanentDelete)

#include "test_s2_no_permanent_delete.moc"
