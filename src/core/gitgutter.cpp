#include "gitgutter.h"
#include "gitsafe.h"
#include "textcodec.h"

#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QRegularExpression>

GitGutter::GitGutter(QObject *parent)
    : QObject(parent)
{
}

QString GitGutter::repoRootFor(const QString &filePath) const
{
    QByteArray out;
    if (GitSafe::run(QFileInfo(filePath).absolutePath(), {"rev-parse", "--show-toplevel"}, &out, 3000) != 0)
        return {};
    return QString::fromUtf8(out).trimmed();
}

void GitGutter::updateForFile(const QString &filePath,
                              const QString &currentContent,
                              const QString &encoding)
{
    m_filePath = filePath;
    m_changes.clear();
    if (!filePath.isEmpty())
        computeChanges(filePath, currentContent, encoding);
    emit gutterUpdated();
}

namespace {

// The editor's text is UTF-8 without a BOM. Bytes in any other encoding
// (a legacy code page, UTF-16, UTF-8 with BOM) are decoded and re-encoded so
// both sides of the diff compare as text. Plain UTF-8 is passed through
// untouched, as is anything the codec cannot decode.
QByteArray asEditorUtf8(const QByteArray &bytes, const QString &encoding)
{
    const QString canonical = TextCodec::canonicalName(encoding);
    if (canonical.isEmpty() || canonical == QLatin1String("UTF-8"))
        return bytes;
    const DecodeResult decoded = TextCodec::decode(bytes, canonical);
    if (decoded.text.isNull() && !bytes.isEmpty())
        return bytes;
    return decoded.text.toUtf8();
}

// Every line end as LF: CRLF and a lone CR (classic Mac) alike, as Scintilla
// counts lines. Both sides of the diff get it, so a CR-only blob compares
// line for line with the editor's text; --ignore-cr-at-eol alone treats a
// whole CR-only file as one line.
QByteArray withLfLineEnds(QByteArray text)
{
    return text.replace("\r\n", "\n").replace('\r', '\n');
}

// git reports the repository's real (symlink-free) top level, so the file's
// path must be resolved the same way or the relative path climbs out of it.
QString resolvedPath(const QString &filePath)
{
    const QFileInfo info(filePath);
    const QString canonical = info.canonicalFilePath();
    return canonical.isEmpty() ? info.absoluteFilePath() : canonical;
}

} // namespace

// Diffs the HEAD blob against the text without ever letting git look at the
// working tree: the blob comes from `git cat-file`, which runs no filter or
// textconv, and the diff runs outside the repository (GitSafe::diffTexts), so
// the repository's config and attributes cannot run programs. A null
// content means "diff the saved file"; an empty one is a buffer whose text
// was all deleted.
void GitGutter::computeChanges(const QString &rawPath, const QString &currentContent,
                               const QString &encoding)
{
    const QString filePath = resolvedPath(rawPath);
    const QString repoRoot = repoRootFor(filePath);
    if (repoRoot.isEmpty())
        return;
    const QString relPath = QDir(repoRoot).relativeFilePath(filePath);

    QByteArray head;
    if (GitSafe::run(repoRoot, {"cat-file", "blob", "HEAD:" + relPath}, &head, 3000) != 0) {
        // In HEAD but unreadable (a partial clone's missing blob, which GitSafe
        // will not fetch): unknown, so no marks. Not in HEAD: new/untracked,
        // every line of unsaved content is Added.
        QByteArray listed;
        const bool inHead = GitSafe::run(repoRoot, {"ls-tree", "-z", "--name-only", "HEAD", "--", relPath},
                                         &listed, 3000) == 0 && !listed.isEmpty();
        if (!inHead && !currentContent.isEmpty())
            m_changes.append({GitLineChange::Added, 1, int(withLfLineEnds(currentContent.toUtf8()).count('\n')) + 1});
        return;
    }

    QByteArray current = currentContent.toUtf8();
    if (currentContent.isNull()) {
        QFile file(filePath);
        if (!file.open(QIODevice::ReadOnly))
            return;
        current = asEditorUtf8(file.readAll(), encoding);
    }
    QByteArray diff;
    const int code = GitSafe::diffTexts(withLfLineEnds(asEditorUtf8(head, encoding)), withLfLineEnds(current),
                                        &diff);
    if (code == 0 || code == 1)  // 1 means "differences found"
        parseDiff(QString::fromUtf8(diff));
}

void GitGutter::parseDiff(const QString &diffOutput)
{
    // Parse @@ -oldStart,oldCount +newStart,newCount @@ headers
    static const QRegularExpression hunkRe(
        R"(^@@ -(\d+)(?:,(\d+))? \+(\d+)(?:,(\d+))? @@)");

    const QStringList lines = diffOutput.split('\n');
    for (const QString &line : lines) {
        QRegularExpressionMatch m = hunkRe.match(line);
        if (!m.hasMatch())
            continue;

        int oldCount = m.captured(2).isEmpty() ? 1 : m.captured(2).toInt();
        int newStart = m.captured(3).toInt();
        int newCount = m.captured(4).isEmpty() ? 1 : m.captured(4).toInt();

        GitLineChange change;
        change.startLine = newStart;

        if (oldCount == 0) {
            // Pure addition
            change.type = GitLineChange::Added;
            change.lineCount = newCount;
        } else if (newCount == 0) {
            // Pure deletion (lines removed after newStart). newStart is 0
            // when the deleted lines were the first ones: shown on line 1,
            // since no line 0 exists to carry the marker.
            change.type = GitLineChange::Deleted;
            change.startLine = qMax(1, newStart);
            change.lineCount = 0;
        } else {
            // Modification (old lines replaced with new lines)
            change.type = GitLineChange::Modified;
            change.lineCount = newCount;
        }

        m_changes.append(change);
    }
}

GitLineChange::Type GitGutter::lineStatus(int line) const
{
    for (const auto &c : m_changes) {
        if (c.type == GitLineChange::Deleted) {
            // Deletion markers appear at a single line position
            if (line == c.startLine)
                return GitLineChange::Deleted;
        } else {
            if (line >= c.startLine && line < c.startLine + c.lineCount)
                return c.type;
        }
    }
    return GitLineChange::Added; // fallback, caller should use hasChangeAt
}

bool GitGutter::hasChangeAt(int line) const
{
    for (const auto &c : m_changes) {
        if (c.type == GitLineChange::Deleted) {
            if (line == c.startLine)
                return true;
        } else {
            if (line >= c.startLine && line < c.startLine + c.lineCount)
                return true;
        }
    }
    return false;
}
