// Line operations, comment toggling, case conversion and column editing
// (spec 3.7.1 rows 15, 24, 25). Whole-line edits go through replaceRange, the
// one replacement point, so each is a single undo step.
#include "editor.h"
#include "core/document.h"

#include <QApplication>
#include <QClipboard>
#include <QHash>
#include <algorithm>

namespace {

QString lineCommentFor(const QString &language)
{
    const QString lang = language.toLower();
    static const QStringList hash = {"python", "py", "bash", "sh", "shell", "yaml", "yml", "ruby"};
    if (hash.contains(lang))
        return QStringLiteral("# ");
    if (lang == QLatin1String("sql") || lang == QLatin1String("lua"))
        return QStringLiteral("-- ");
    return QStringLiteral("// ");
}

// Adds the marker after each line's indentation, or removes it from every
// line when all non-blank lines already carry it (blank lines are ignored).
QString toggleLineComments(const QString &text, const QString &marker)
{
    const QString bare = marker.trimmed();
    QStringList lines = text.split(QLatin1Char('\n'));
    const bool all = std::all_of(lines.cbegin(), lines.cend(), [&](const QString &l) {
        return l.trimmed().isEmpty() || l.trimmed().startsWith(bare);
    });
    for (QString &line : lines) {
        if (all) {
            const int at = int(line.indexOf(bare));
            if (at < 0)
                continue;
            const bool space = line.mid(at + bare.size(), 1) == QLatin1String(" ");
            line.remove(at, bare.size() + (space ? 1 : 0));
        } else if (!line.trimmed().isEmpty() || lines.size() == 1) {
            int indent = 0;
            while (indent < line.size() && line.at(indent).isSpace())
                ++indent;
            line.insert(indent, marker);
        }
    }
    return lines.join(QLatin1Char('\n'));
}

QString toggleBlockComment(const QString &text)
{
    const QString trimmed = text.trimmed();
    if (trimmed.startsWith(QLatin1String("<!-- ")) && trimmed.endsWith(QLatin1String(" -->"))) {
        QString out = text;
        return out.replace(trimmed, trimmed.mid(5, trimmed.size() - 9));
    }
    return QStringLiteral("<!-- ") + text + QStringLiteral(" -->");
}

QString titleCase(QString text)
{
    bool capitalizeNext = true;
    for (QChar &ch : text) {
        if (ch.isLetter()) {
            ch = capitalizeNext ? ch.toUpper() : ch.toLower();
            capitalizeNext = false;
        } else if (ch.isSpace() || ch == QLatin1Char('-') || ch == QLatin1Char('_')) {
            capitalizeNext = true;
        }
    }
    return text;
}

} // namespace

void Editor::duplicateLine()
{
    send(send(SCI_GETSELECTIONEMPTY) ? SCI_LINEDUPLICATE : SCI_SELECTIONDUPLICATE);
    notifyCaret();
}

void Editor::deleteLine()
{
    send(SCI_LINEDELETE);
    notifyCaret();
}

void Editor::moveLineUp()
{
    send(SCI_MOVESELECTEDLINESUP);
    notifyCaret();
}

void Editor::moveLineDown()
{
    send(SCI_MOVESELECTEDLINESDOWN);
    notifyCaret();
}

void Editor::transformLines(const std::function<QString(const QString &)> &fn)
{
    applyTextTransform(TransformScope::LinesOrCurrentLine, fn);
}

void Editor::toggleComment()
{
    const QString lang = language().toLower();
    if (lang == QLatin1String("html") || lang == QLatin1String("xml") || lang == QLatin1String("htm")) {
        applyTextTransform(hasSelection() ? TransformScope::Selection : TransformScope::LinesOrCurrentLine,
                           toggleBlockComment);
        return;
    }
    const QString marker = lineCommentFor(lang);
    transformLines([&marker](const QString &text) { return toggleLineComments(text, marker); });
}

void Editor::sortLinesAscending()
{
    if (!hasSelection())
        return;
    transformLines([](const QString &text) {
        QStringList lines = text.split(QLatin1Char('\n'));
        lines.sort(Qt::CaseInsensitive);
        return lines.join(QLatin1Char('\n'));
    });
}

void Editor::sortLinesDescending()
{
    if (!hasSelection())
        return;
    transformLines([](const QString &text) {
        QStringList lines = text.split(QLatin1Char('\n'));
        lines.sort(Qt::CaseInsensitive);
        std::reverse(lines.begin(), lines.end());
        return lines.join(QLatin1Char('\n'));
    });
}

void Editor::removeDuplicateLines()
{
    if (!hasSelection())
        return;
    transformLines([](const QString &text) {
        QStringList lines = text.split(QLatin1Char('\n'));
        lines.removeDuplicates();
        return lines.join(QLatin1Char('\n'));
    });
}

void Editor::trimTrailingWhitespace()
{
    applyTextTransform(TransformScope::Document, [](const QString &text) {
        QStringList lines = text.split(QLatin1Char('\n'));
        for (QString &line : lines) {
            int end = int(line.size());
            while (end > 0 && line.at(end - 1).isSpace())
                --end;
            line.truncate(end);
        }
        return lines.join(QLatin1Char('\n'));
    });
}

// No selection: the current line and the next become one, joined by a space.
void Editor::joinLines()
{
    if (!hasSelection()) {
        const int line = currentLine();
        if (line >= lineCount())
            return;
        const int eol = positionFromLine(line) + lineLength(line);
        replaceRange(eol, positionFromLine(line + 1), QStringLiteral(" "), false);
        return;
    }
    transformLines([](const QString &text) { return QString(text).replace(QLatin1Char('\n'), QLatin1Char(' ')).simplified(); });
}

void Editor::toUpperCase()
{
    applyTextTransform(TransformScope::Selection, [](const QString &t) { return t.toUpper(); });
}

void Editor::toLowerCase()
{
    applyTextTransform(TransformScope::Selection, [](const QString &t) { return t.toLower(); });
}

void Editor::toTitleCase()
{
    applyTextTransform(TransformScope::Selection, titleCase);
}

// The start of every selection (the rows of a rectangle, or the carets), in
// document order, with its virtual space: the columns past the end of a line
// shorter than the rectangle's left edge.
QVector<QPair<sptr_t, sptr_t>> Editor::selectionSpans() const
{
    QVector<QPair<sptr_t, sptr_t>> spans;
    for (sptr_t i = 0; i < send(SCI_GETSELECTIONS); ++i)
        spans.append({send(SCI_GETSELECTIONNSTART, i), send(SCI_GETSELECTIONNSTARTVIRTUALSPACE, i)});
    std::sort(spans.begin(), spans.end());
    return spans;
}

// texts[i] goes in at the start of span i, as one undo step. A short line is
// first padded with spaces up to the rectangle's column, as Notepad++ does;
// virtual space counts display columns, so a tab before it is already
// allowed for. Ascending, with the shift of earlier insertions carried, so
// undo returns the caret to the first row. The caret ends after the last
// insertion.
void Editor::insertAtSpans(const QStringList &texts)
{
    if (isReadOnly())
        return;
    const QVector<QPair<sptr_t, sptr_t>> spans = selectionSpans();
    sptr_t shift = 0;
    sptr_t caret = caretPos();
    send(SCI_BEGINUNDOACTION);
    for (int i = 0; i < spans.size(); ++i) {
        const QByteArray utf8 = QByteArray(int(spans.at(i).second), ' ')
            + (i < texts.size() ? texts.at(i).toUtf8() : QByteArray());
        const sptr_t at = spans.at(i).first + shift;
        send(SCI_INSERTTEXT, at, reinterpret_cast<sptr_t>(utf8.constData()));
        shift += utf8.size();
        caret = at + utf8.size();
    }
    send(SCI_ENDUNDOACTION);
    send(SCI_SETSELECTIONMODE, SC_SEL_STREAM);
    send(SCI_CANCEL);
    setSelectionBytes(caret, caret);
}

void Editor::insertTextAtColumn(const QString &text)
{
    QStringList texts;
    texts.fill(text, int(send(SCI_GETSELECTIONS)));
    insertAtSpans(texts);
}

void Editor::insertNumbersAtColumn(int initial, int increment, bool leadingZeros)
{
    const int rows = int(send(SCI_GETSELECTIONS));
    const int width = int(QString::number(initial + (rows - 1) * increment).size());
    QStringList numbers;
    for (int i = 0; i < rows; ++i) {
        const QString n = QString::number(initial + i * increment);
        numbers.append(leadingZeros ? n.rightJustified(width, QLatin1Char('0')) : n);
    }
    insertAtSpans(numbers);
}

void Editor::deleteColumnSelection()
{
    send(SCI_CLEAR);
    notifyCaret();
}

// One clipboard line per row of the rectangle.
void Editor::pasteAtColumn()
{
    const QString clip = QApplication::clipboard()->text();
    if (clip.isEmpty())
        return;
    QStringList lines = clip.split(QLatin1Char('\n'));
    for (QString &line : lines) {
        if (line.endsWith(QLatin1Char('\r')))
            line.chop(1);
    }
    insertAtSpans(lines);
}

// Remove Bookmarked / Unmarked Lines, as Notepad++ does them: each run of
// listed lines is deleted where it is, last run first, in one undo action.
// Scintilla moves a line's markers with its text, so the surviving lines keep
// their bookmarks, and Undo re-inserts the removed lines in front of them
// without taking those bookmarks away. The text result is the one
// TextTransforms::keepLines gives.
namespace {

// Bookmarks before and after a line removal, by container undo token.
// Shared by every view: any view of the document may perform the Undo.
struct BookmarkSnapshot {
    QSet<int> before;
    QSet<int> after;
};
QHash<int, BookmarkSnapshot> &bookmarkSnapshots()
{
    static QHash<int, BookmarkSnapshot> snapshots;
    return snapshots;
}

// 1-based bookmarks renumbered for the removal of `removed` (0-based,
// sorted); those on removed lines are dropped.
QSet<int> bookmarksAfterRemoving(const QSet<int> &before, const QList<int> &removed)
{
    QSet<int> after;
    for (int line : before) {
        const auto below = std::lower_bound(removed.begin(), removed.end(), line - 1);
        if (below != removed.end() && *below == line - 1)
            continue;
        after.insert(line - int(below - removed.begin()));
    }
    return after;
}

} // namespace

// Undo or Redo of a removeLines group: its bookmarks are set as they were
// before or after it. Scintilla does not record markers in its undo history,
// and an Undo that re-inserts lines at a line start (or refills a buffer that
// was emptied) would otherwise move or drop them (gate M1).
void Editor::restoreBookmarkSnapshot(int token, bool undone)
{
    const auto it = bookmarkSnapshots().constFind(token);
    if (it != bookmarkSnapshots().constEnd())
        setBookmarks(undone ? it->before : it->after);
}

bool Editor::removeLines(const QSet<int> &lines)
{
    const int count = int(send(SCI_GETLINECOUNT));
    const bool trailingEol = count > 1 && send(SCI_LINELENGTH, count - 1) == 0;
    const int real = trailingEol ? count - 1 : count;
    QList<int> order;
    for (int line : lines) {
        if (line >= 0 && line < real)
            order.append(line);
    }
    if (order.isEmpty() || isReadOnly())
        return false;
    std::sort(order.begin(), order.end());
    static int nextToken = 0;
    const int token = ++nextToken;
    const QSet<int> before = bookmarks();
    bookmarkSnapshots().insert(token, {before, bookmarksAfterRemoving(before, order)});
    send(SCI_BEGINUNDOACTION);
    // A container action at each end: whichever way the group is undone or
    // redone, the last one restores the bookmarks once the text is back.
    send(SCI_ADDUNDOACTION, token, UNDO_NONE);
    for (int end = int(order.size()) - 1; end >= 0;) {
        int begin = end;
        while (begin > 0 && order.at(begin - 1) == order.at(begin) - 1)
            --begin;
        deleteLineRun(order.at(begin), order.at(end), real, trailingEol);
        end = begin - 1;
    }
    send(SCI_ADDUNDOACTION, token, UNDO_NONE);
    send(SCI_ENDUNDOACTION);
    restoreBookmarkSnapshot(token, false);  // emptying the buffer drops every marker
    return true;
}

// Deletes lines first..last of `lines` real lines. A removed line's markers go
// first: Scintilla would otherwise merge them into a line that stays.
void Editor::deleteLineRun(int first, int last, int lines, bool trailingEol)
{
    for (int line = first; line <= last; ++line)
        send(SCI_MARKERDELETE, line, -1);
    const bool all = first == 0 && last == lines - 1;
    sptr_t from = send(SCI_POSITIONFROMLINE, first);
    sptr_t to = send(SCI_POSITIONFROMLINE, last + 1);
    if (all && trailingEol) {
        to = send(SCI_GETLINEENDPOSITION, last);  // only the final EOL is left
    } else if (last == lines - 1 && !trailingEol) {
        // The last line has no EOL of its own: the one before it goes instead.
        from = first == 0 ? 0 : send(SCI_GETLINEENDPOSITION, first - 1);
        to = send(SCI_GETLENGTH);
    }
    send(SCI_DELETERANGE, from, to - from);
}
