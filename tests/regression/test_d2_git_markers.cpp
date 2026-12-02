// D2 suite, git change markers (item 8), driven through the Editor: the
// gutter refreshes 1 s after an edit, and the markers are read back from
// Scintilla. The A1 hardening suites (test_a1_git_gutter, test_a1_git_vectors)
// still guard that no repository program runs.
#include "test_d2_session_files.h"

#include "ui/editorids.h"

#include <QProcess>
#include <QStandardPaths>

using namespace d2;
using namespace EditorIds;

namespace {

// git's exit code, or -1 if it did not finish. Output is discarded.
int runGit(const QString &dir, const QStringList &args)
{
    QProcess proc;
    proc.setWorkingDirectory(dir);
    proc.setStandardInputFile(QProcess::nullDevice());
    proc.start(QStringLiteral("git"), args);
    if (!proc.waitForFinished(10000))
        return -1;
    return proc.exitStatus() == QProcess::NormalExit ? proc.exitCode() : -1;
}

// A repository holding one committed file, a.txt, with exactly these bytes.
struct CommittedFile {
    regression::TempDir repoDir;
    QString file = repoDir.filePath(QStringLiteral("a.txt"));

    bool commit(const QByteArray &bytes)
    {
        return runGit(repoDir.path(), {"init", "-q"}) == 0 && regression::writeBytes(file, bytes)
            && runGit(repoDir.path(), {"-c", "core.autocrlf=false", "add", "a.txt"}) == 0
            && runGit(repoDir.path(), {"-c", "user.name=t", "-c", "user.email=t@t", "-c",
                                       "commit.gpgsign=false", "commit", "-q", "--no-verify", "-m", "c"}) == 0;
    }
};

// "2:M 5:D": each line with a git marker, 1-based, A/M/D.
QString gitMarkers(Editor *editor)
{
    QStringList parts;
    for (int line = 0; line < editor->lineCount(); ++line) {
        const int mask = int(editor->send(SCI_MARKERGET, line)) & MASK_GIT;
        const char *kind = (mask & (1 << MARK_GIT_ADDED)) ? "A"
                         : (mask & (1 << MARK_GIT_MODIFIED)) ? "M"
                         : (mask & (1 << MARK_GIT_DELETED)) ? "D" : nullptr;
        if (kind) parts << QStringLiteral("%1:%2").arg(line + 1).arg(QLatin1String(kind));
    }
    return parts.join(QLatin1Char(' '));
}

// Opens path and types "X" at the start of line 2 (1-based).
Editor *openAndEditLineTwo(MainWindow &window, const QString &path)
{
    Editor *editor = window.openFile(path);
    if (!editor) return nullptr;
    editor->setFocus();
    moveTo(editor, editor->toPlainText().indexOf(QLatin1Char('\n')) + 1);
    typeText(editor, QStringLiteral("X"));
    return editor;
}

constexpr int kGutterWaitMs = 8000;

} // namespace

// The HEAD blob of a legacy-encoded file was diffed as raw bytes against the
// editor's UTF-8, so every line with a non-ASCII character showed as changed.
// (CRLF files are already handled: diffTexts passes --ignore-cr-at-eol, see
// test_a1_git_vectors crlfFileShowsNoFalseMarks.)
void TestD2SessionFiles::gitMarkersDecodeLegacyEncodedFiles()
{
    if (QStandardPaths::findExecutable(QStringLiteral("git")).isEmpty()) QSKIP("git is not installed");
    CommittedFile repo;
    QVERIFY(repo.commit("caf\xe9 cr\xe8me\nl2\nl3\n"));
    MainWindow window;
    window.show();
    Editor *editor = openAndEditLineTwo(window, repo.file);
    QVERIFY(editor);
    QVERIFY2(!editor->document()->encoding().startsWith(QLatin1String("UTF-8")),
             qPrintable(editor->document()->encoding()));
    QTRY_COMPARE_WITH_TIMEOUT(gitMarkers(editor), QStringLiteral("2:M"), kGutterWaitMs);
}

// The repository reached through a symlinked folder: git reports the real
// top level, so a path through the link gave a "../.." relative path.
void TestD2SessionFiles::gitMarkersFollowSymlinkedFolder()
{
    if (QStandardPaths::findExecutable(QStringLiteral("git")).isEmpty()) QSKIP("git is not installed");
    CommittedFile repo;
    QVERIFY(repo.commit("l1\nl2\nl3\n"));
    regression::TempDir links;
    const QString link = links.filePath(QStringLiteral("linked-repo"));
    QVERIFY(QFile::link(repo.repoDir.path(), link));
    MainWindow window;
    window.show();
    Editor *editor = openAndEditLineTwo(window, link + QStringLiteral("/a.txt"));
    QVERIFY(editor);
    QTRY_COMPARE_WITH_TIMEOUT(gitMarkers(editor), QStringLiteral("2:M"), kGutterWaitMs);
}

// A symlink to the committed file, kept outside the repository.
void TestD2SessionFiles::gitMarkersFollowSymlinkedFile()
{
    if (QStandardPaths::findExecutable(QStringLiteral("git")).isEmpty()) QSKIP("git is not installed");
    CommittedFile repo;
    QVERIFY(repo.commit("l1\nl2\nl3\n"));
    regression::TempDir links;
    const QString link = links.filePath(QStringLiteral("a-link.txt"));
    QVERIFY(QFile::link(repo.file, link));
    MainWindow window;
    window.show();
    Editor *editor = openAndEditLineTwo(window, link);
    QVERIFY(editor);
    QTRY_COMPARE_WITH_TIMEOUT(gitMarkers(editor), QStringLiteral("2:M"), kGutterWaitMs);
}

// Deleting the first line gives the hunk "-1 +0,0": a deletion before line 1,
// which no line ever matched. It is shown on line 1.
void TestD2SessionFiles::gitMarkerShowsDeletionBeforeFirstLine()
{
    if (QStandardPaths::findExecutable(QStringLiteral("git")).isEmpty()) QSKIP("git is not installed");
    CommittedFile repo;
    QVERIFY(repo.commit("l1\nl2\nl3\n"));
    MainWindow window;
    window.show();
    Editor *editor = window.openFile(repo.file);
    QVERIFY(editor);
    editor->setFocus();
    selectRange(editor, 0, 3);
    keyChord(editor, Qt::Key_Delete);
    QCOMPARE(editor->toPlainText(), QStringLiteral("l2\nl3\n"));
    QTRY_COMPARE_WITH_TIMEOUT(gitMarkers(editor), QStringLiteral("1:D"), kGutterWaitMs);
}
