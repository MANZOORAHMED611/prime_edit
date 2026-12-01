#include "searchengine.h"
#include <QDirIterator>
#include <QFile>
#include <QTextStream>
#include <QFileInfo>

SearchEngine::SearchEngine(QObject *parent)
    : QObject(parent)
{
}

QString SearchEngine::expandEscapes(const QString &text)
{
    QString result;
    result.reserve(text.length());

    for (int i = 0; i < text.length(); ++i) {
        if (text.at(i) == '\\' && i + 1 < text.length()) {
            QChar next = text.at(i + 1);
            if (next == 'n') { result += '\n'; ++i; }
            else if (next == 'r') { result += '\r'; ++i; }
            else if (next == 't') { result += '\t'; ++i; }
            else if (next == '0') { result += QChar(0); ++i; }
            else if (next == '\\') { result += '\\'; ++i; }
            else if (next == 'x' && i + 3 < text.length()) {
                QString hex = text.mid(i + 2, 2);
                bool ok;
                int val = hex.toInt(&ok, 16);
                if (ok) {
                    result += QChar(val);
                    i += 3;
                } else {
                    result += text.at(i);
                }
            } else {
                result += text.at(i);
            }
        } else {
            result += text.at(i);
        }
    }
    return result;
}

namespace {

// A word character: a letter, digit or combining mark in any script, or '_'.
// Not \w, which in the system PCRE2 leaves out combining marks and would cut
// an Arabic word before its harakat.
const QString kWordClass = QStringLiteral("[\\p{L}\\p{N}\\p{M}_]");

// Scintilla's character classes: word, space (line ends too), punctuation.
QString classOf(char32_t c)
{
    if (QChar::isLetterOrNumber(c) || QChar::isMark(c) || c == U'_')
        return kWordClass;
    if (QChar::isSpace(c))
        return QStringLiteral("\\s");
    return QStringLiteral("[^\\p{L}\\p{N}\\p{M}_\\s]");
}

// Whole word as Notepad++ (Scintilla) has it: a word edge is any change of
// character class, so the character before the match is not of the class
// of the literal's first character, nor the one after of its last's
// ("foo." matches in "foo.bar", not in "foo.."). A regex's edges are not
// known, so it takes word characters on both sides.
QString wholeWordPattern(const QString &core, const QString &literal)
{
    const QList<uint> chars = literal.toUcs4();
    const QString before = chars.isEmpty() ? kWordClass : classOf(chars.first());
    const QString after = chars.isEmpty() ? kWordClass : classOf(chars.last());
    return "(?<!" + before + ")(?:" + core + ")(?!" + after + ")";
}

} // namespace

QRegularExpression SearchEngine::buildRegex(
    const QString &pattern, const Options &opts)
{
    const QString literal = opts.mode == Normal     ? pattern
                            : opts.mode == Extended ? expandEscapes(pattern)
                                                    : QString();
    QString regexPattern = opts.mode == Regex ? pattern : QRegularExpression::escape(literal);
    if (opts.wholeWord)
        regexPattern = wholeWordPattern(regexPattern, literal);

    // Notepad++: ^ and $ match at every line, and a line ends at \r\n, \r
    // or \n (PCRE2's ANYCRLF newline convention, which must lead the pattern).
    // \w, \d and \b in a user's regex are Unicode-aware.
    QRegularExpression::PatternOptions regexOpts =
        QRegularExpression::UseUnicodePropertiesOption;
    if (opts.mode == Regex) {
        regexPattern.prepend(QStringLiteral("(*ANYCRLF)"));
        regexOpts |= QRegularExpression::MultilineOption;
    }
    if (!opts.caseSensitive) {
        regexOpts |= QRegularExpression::CaseInsensitiveOption;
    }
    if (opts.dotMatchesNewline) {
        regexOpts |= QRegularExpression::DotMatchesEverythingOption;
    }

    return QRegularExpression(regexPattern, regexOpts);
}

// The user's own pattern is checked first, so the position refers to it and
// not to what buildRegex wraps around it.
QString SearchEngine::patternError(const QString &pattern, const Options &opts)
{
    if (opts.mode != Regex || pattern.isEmpty())
        return {};
    const QRegularExpression own(pattern);
    if (!own.isValid())
        return tr("Invalid regular expression: %1 at position %2")
            .arg(own.errorString())
            .arg(own.patternErrorOffset());
    const QRegularExpression built = buildRegex(pattern, opts);
    return built.isValid() ? QString() : tr("Invalid regular expression: %1").arg(built.errorString());
}

QVector<SearchResult> SearchEngine::findAll(
    const QString &text, const QString &pattern, const Options &opts)
{
    QVector<SearchResult> results;
    if (pattern.isEmpty()) return results;

    QRegularExpression regex = buildRegex(pattern, opts);
    if (!regex.isValid()) return results;

    // Pre-compute line start offsets
    QVector<int> lineStarts;
    lineStarts.append(0);
    for (int i = 0; i < text.length(); ++i) {
        if (text.at(i) == '\n') {
            lineStarts.append(i + 1);
        }
    }

    QRegularExpressionMatchIterator it = regex.globalMatch(text);
    while (it.hasNext()) {
        QRegularExpressionMatch match = it.next();
        int pos = match.capturedStart();

        // Binary search for line number
        int lineNum = static_cast<int>(std::upper_bound(lineStarts.begin(), lineStarts.end(), pos) - lineStarts.begin());
        int lineStart = lineStarts[lineNum - 1];
        int lineEnd = (lineNum < lineStarts.size()) ? lineStarts[lineNum] - 1 : text.length();

        SearchResult result;
        result.line = lineNum;
        result.column = pos - lineStart;
        result.length = match.capturedLength();
        result.lineText = text.mid(lineStart, lineEnd - lineStart);
        results.append(result);
    }

    return results;
}

SearchResult SearchEngine::findNext(
    const QString &text, int fromPos,
    const QString &pattern, const Options &opts)
{
    SearchResult result;
    if (pattern.isEmpty()) return result;

    QRegularExpression regex = buildRegex(pattern, opts);
    if (!regex.isValid()) return result;

    QRegularExpressionMatch match;

    if (opts.searchBackward) {
        QRegularExpressionMatchIterator it = regex.globalMatch(text);
        int bestPos = -1;
        while (it.hasNext()) {
            QRegularExpressionMatch m = it.next();
            if (m.capturedStart() < fromPos) {
                bestPos = m.capturedStart();
                match = m;
            }
        }
        if (bestPos < 0 && opts.wrapAround) {
            it = regex.globalMatch(text);
            while (it.hasNext()) {
                match = it.next();
            }
        }
        if (!match.hasMatch()) return result;
    } else {
        match = regex.match(text, fromPos);
        if (!match.hasMatch() && opts.wrapAround) {
            match = regex.match(text, 0);
        }
        if (!match.hasMatch()) return result;
    }

    int pos = match.capturedStart();
    int lineNum = 1;
    int lineStart = 0;
    for (int i = 0; i < pos && i < text.length(); ++i) {
        if (text.at(i) == '\n') {
            lineNum++;
            lineStart = i + 1;
        }
    }

    QStringList lines = text.split('\n');
    result.line = lineNum;
    result.column = pos - lineStart;
    result.length = match.capturedLength();
    result.lineText = (lineNum - 1 < lines.size())
                          ? lines.at(lineNum - 1)
                          : QString();

    return result;
}

namespace {

// The last match, in the run of matches found from `lo` on, that starts in
// [lo, hi) and lies before `before`: it starts before it and ends at or
// before it, so the match never runs across the caret.
SearchEngine::Match lastMatchIn(const QRegularExpression &regex, const QString &text, int lo, int hi, int before)
{
    SearchEngine::Match best;
    QRegularExpressionMatchIterator it = regex.globalMatch(text, lo);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        if (m.capturedStart() >= hi)
            break;
        if (m.capturedStart() < before && m.capturedEnd() <= before)
            best = {int(m.capturedStart()), int(m.capturedLength())};
    }
    return best;
}

// Where a window that should start at `from` starts: the line start (after
// \n, \r or \r\n) at or before it, looked for at most `window` further back;
// `from` itself when that stretch has no line end (one long line).
int windowStart(const QString &text, int from, int window)
{
    if (from <= 0)
        return 0;
    for (int i = from - 1; i >= qMax(0, from - window); --i) {
        const QChar c = text.at(i);
        if (c == '\n' || c == '\r')
            return i + (c == '\r' && i + 1 < text.size() && text.at(i + 1) == '\n' ? 2 : 1);
    }
    return from;
}

// Find Previous: windows of doubling size are scanned back from `before`,
// each from a line start where there is one near, so the run of matches
// lines up as it does from the top (\w+ finds whole words), and always
// against the whole text so ^ and lookbehind keep their context. A press
// costs about the distance to the match, not a scan from the start.
SearchEngine::Match lastMatchBefore(const QRegularExpression &regex, const QString &text, int before)
{
    for (int hi = before, window = 4096; hi > 0; window *= 2) {
        const int lo = qMin(hi, windowStart(text, hi - window, window));
        const SearchEngine::Match found = lastMatchIn(regex, text, lo, hi, before);
        if (found.start >= 0)
            return found;
        hi = lo;
    }
    return {};
}

} // namespace

SearchEngine::Match SearchEngine::findMatch(
    const QString &text, int fromPos, const QString &pattern, const Options &opts) const
{
    const QRegularExpression regex = buildRegex(pattern, opts);
    if (pattern.isEmpty() || !regex.isValid())
        return {};
    if (opts.searchBackward) {
        const Match before = lastMatchBefore(regex, text, fromPos);
        return (before.start < 0 && opts.wrapAround) ? lastMatchBefore(regex, text, int(text.size()) + 1)
                                                     : before;
    }
    QRegularExpressionMatch m = regex.match(text, fromPos);
    if (!m.hasMatch() && opts.wrapAround)
        m = regex.match(text, 0);
    return m.hasMatch() ? Match{int(m.capturedStart()), int(m.capturedLength())} : Match{};
}

int SearchEngine::matchCount(
    const QString &text, const QString &pattern, const Options &opts)
{
    return findAll(text, pattern, opts).size();
}

QString SearchEngine::replaceInText(
    const QString &text, const QString &pattern,
    const QString &replacement, const Options &opts)
{
    return replaceInRange(text, 0, int(text.size()), pattern, replacement, opts);
}

namespace {

// Calls f for each match inside [from, to), searched in the whole text so
// ^, $ and lookarounds see what lies around the range.
template <typename F>
void forEachMatchIn(const QRegularExpression &regex, const QString &text, int from, int to, F f)
{
    QRegularExpressionMatchIterator it = regex.globalMatch(text, from);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        if (m.capturedStart() > to)
            break;
        if (m.capturedEnd() <= to)
            f(m);
    }
}

} // namespace

int SearchEngine::matchCountIn(const QString &text, int from, int to, const QString &pattern,
                               const Options &opts) const
{
    const QRegularExpression regex = buildRegex(pattern, opts);
    int count = 0;
    if (!pattern.isEmpty() && regex.isValid())
        forEachMatchIn(regex, text, from, to, [&count](const QRegularExpressionMatch &) { ++count; });
    return count;
}

QString SearchEngine::replaceInRange(const QString &text, int from, int to, const QString &pattern,
                                     const QString &replacement, const Options &opts) const
{
    const QStringView range = QStringView(text).mid(from, to - from);
    const QRegularExpression regex = buildRegex(pattern, opts);
    if (pattern.isEmpty() || !regex.isValid())
        return range.toString();
    QString result;
    qsizetype copied = from;
    forEachMatchIn(regex, text, from, to, [&](const QRegularExpressionMatch &match) {
        result += QStringView(text).mid(copied, match.capturedStart() - copied);
        result += replacementFor(match, replacement, opts.mode);
        copied = match.capturedEnd();
    });
    result += QStringView(text).mid(copied, to - copied);
    return result;
}

QVector<SearchEngine::Replacement> SearchEngine::replacements(const QString &text, int from, int to,
                                                             const QString &pattern, const QString &replacement,
                                                             const Options &opts) const
{
    QVector<Replacement> out;
    const QRegularExpression regex = buildRegex(pattern, opts);
    if (pattern.isEmpty() || !regex.isValid())
        return out;
    forEachMatchIn(regex, text, from, to, [&](const QRegularExpressionMatch &match) {
        out.append({int(match.capturedStart()), int(match.capturedLength()),
                    replacementFor(match, replacement, opts.mode)});
    });
    return out;
}

std::optional<QString> SearchEngine::replacementAt(const QString &text, int start, int end, const QString &pattern,
                                                   const QString &replacement, const Options &opts) const
{
    const QRegularExpression regex = buildRegex(pattern, opts);
    if (pattern.isEmpty() || !regex.isValid() || start < 0 || end < start || end > text.size())
        return std::nullopt;
    const QRegularExpressionMatch match =
        regex.match(text, start, QRegularExpression::NormalMatch, QRegularExpression::AnchorAtOffsetMatchOption);
    if (!match.hasMatch() || match.capturedEnd() != end)
        return std::nullopt;
    return replacementFor(match, replacement, opts.mode);
}

QString SearchEngine::replacementFor(const QRegularExpressionMatch &match, const QString &replacement, Mode mode)
{
    switch (mode) {
    case Regex:
        return expandReplacement(match, replacement);
    case Extended:
        return expandEscapes(replacement);
    case Normal:
        break;
    }
    return replacement;
}

namespace {

// The group whose digits start at `at`: two digits when that group exists,
// otherwise one. `at` is left on the last digit used.
int groupNumber(const QRegularExpressionMatch &match, const QString &s, int &at)
{
    const int one = s.at(at).digitValue();
    if (at + 1 < s.size() && s.at(at + 1).isDigit()) {
        const int two = one * 10 + s.at(at + 1).digitValue();
        if (two <= match.lastCapturedIndex()) {
            ++at;
            return two;
        }
    }
    return one;
}

QChar escapedChar(QChar c)
{
    if (c == 'n') return '\n';
    if (c == 'r') return '\r';
    if (c == 't') return '\t';
    return c;
}

} // namespace

QString SearchEngine::expandReplacement(const QRegularExpressionMatch &match, const QString &replacement)
{
    const QString &s = replacement;
    QString out;
    for (int i = 0; i < s.size(); ++i) {
        const QChar c = s.at(i);
        const QChar next = i + 1 < s.size() ? s.at(i + 1) : QChar();
        const int close = (c == '$' && next == '{') ? int(s.indexOf('}', i + 2)) : -1;
        bool braced = false;
        const int group = close > 0 ? s.mid(i + 2, close - i - 2).toInt(&braced) : -1;
        if (braced && group >= 0) {
            out += match.captured(group);
            i = close;
        } else if ((c == '$' || c == '\\') && next.isDigit()) {
            ++i;
            out += match.captured(groupNumber(match, s, i));
        } else if (c == '$' && (next == '&' || next == '$')) {
            out += next == '&' ? match.captured(0) : QStringLiteral("$");
            ++i;
        } else if (c == '\\' && i + 1 < s.size()) {
            out += escapedChar(next);
            ++i;
        } else {
            out += c;
        }
    }
    return out;
}

void SearchEngine::findInFiles(
    const QString &directory, const QString &pattern,
    const QString &fileFilter, const Options &opts,
    bool recursive, bool includeHidden)
{
    if (pattern.isEmpty()) {
        emit fileSearchFinished(0, 0);
        return;
    }

    QRegularExpression regex = buildRegex(pattern, opts);
    if (!regex.isValid()) {
        emit fileSearchFinished(0, 0);
        return;
    }

    QStringList filters = fileFilter.split(';', Qt::SkipEmptyParts);
    for (QString &f : filters) {
        f = f.trimmed();
    }
    if (filters.isEmpty()) {
        filters << "*";
    }

    QDirIterator::IteratorFlags flags = QDirIterator::NoIteratorFlags;
    if (recursive) flags |= QDirIterator::Subdirectories;

    QDir::Filters dirFilters = QDir::Files | QDir::Readable;
    if (includeHidden) dirFilters |= QDir::Hidden;

    int totalHits = 0;
    int totalFiles = 0;

    QDirIterator dirIt(directory, filters, dirFilters, flags);

    while (dirIt.hasNext()) {
        QString filePath = dirIt.next();
        emit fileSearchProgress(filePath);

        QFile file(filePath);
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) continue;

        QTextStream stream(&file);
        QString content = stream.readAll();
        file.close();

        QVector<SearchResult> results = findAll(content, pattern, opts);
        if (!results.isEmpty()) {
            totalFiles++;
            for (SearchResult &r : results) {
                r.filePath = filePath;
                emit fileSearchResult(r);
                totalHits++;
            }
        }
    }

    emit fileSearchFinished(totalHits, totalFiles);
}

void SearchEngine::searchLargeFile(
    const QString &filePath, const QString &pattern, const Options &opts)
{
    if (pattern.isEmpty()) {
        emit largeFileSearchFinished(0);
        return;
    }

    QRegularExpression regex = buildRegex(pattern, opts);
    if (!regex.isValid()) {
        emit largeFileSearchFinished(0);
        return;
    }

    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        emit largeFileSearchFinished(0);
        return;
    }

    qint64 fileSize = file.size();
    uchar *data = file.map(0, fileSize);
    if (!data) {
        file.close();
        emit largeFileSearchFinished(0);
        return;
    }

    int totalHits = 0;
    qint64 lineNum = 1;
    constexpr qint64 CHUNK_SIZE = 1024 * 1024; // 1MB chunks

    qint64 lastMatchEnd = 0;
    for (qint64 offset = 0; offset < fileSize; ) {
        qint64 chunkEnd = qMin(offset + CHUNK_SIZE + 4096, fileSize);
        qint64 chunkLen = chunkEnd - offset;

        QString chunk = QString::fromUtf8(
            reinterpret_cast<const char *>(data + offset),
            static_cast<int>(chunkLen));

        QRegularExpressionMatchIterator it = regex.globalMatch(chunk);
        while (it.hasNext()) {
            QRegularExpressionMatch match = it.next();
            qint64 absolutePos = offset + match.capturedStart();

            // Skip if this match was already reported in previous chunk's overlap
            if (absolutePos < lastMatchEnd) continue;
            // Skip matches that start in the overlap zone of next chunk
            if (match.capturedStart() >= CHUNK_SIZE && offset + CHUNK_SIZE < fileSize) continue;

            lastMatchEnd = absolutePos + match.capturedLength();

            int matchPos = match.capturedStart();
            int localLine = chunk.left(matchPos).count('\n');

            SearchResult result;
            result.filePath = filePath;
            result.line = static_cast<int>(lineNum + localLine);
            result.column = matchPos;
            result.length = match.capturedLength();

            // Extract the line text around the match
            int lineBegin = chunk.lastIndexOf('\n', matchPos) + 1;
            int lineEnd = chunk.indexOf('\n', matchPos);
            if (lineEnd < 0) lineEnd = chunk.length();
            result.lineText = chunk.mid(lineBegin, lineEnd - lineBegin);

            emit largeFileSearchResult(result);
            totalHits++;
        }

        // Count newlines only in non-overlapping portion
        qint64 countEnd = qMin(offset + CHUNK_SIZE, fileSize);
        for (qint64 i = offset; i < countEnd; ++i) {
            if (data[i] == '\n') lineNum++;
        }

        int pct = static_cast<int>(offset * 100 / fileSize);
        emit largeFileSearchProgress(pct);

        offset += CHUNK_SIZE; // advance by CHUNK_SIZE, not chunkEnd
    }

    file.unmap(data);
    file.close();
    emit largeFileSearchFinished(totalHits);
}
