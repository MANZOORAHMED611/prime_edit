// SearchEngine's searches over files: Find in Files (a folder of files read
// whole) and the large-file search (one memory-mapped file read in chunks).
// Split from searchengine.cpp to keep each file under 500 lines.
#include "searchengine.h"

#include <QDirIterator>
#include <QFile>
#include <QTextStream>

namespace {

// "*.cpp; *.h" as name filters, trimmed; every file when none is given.
QStringList nameFilters(const QString &fileFilter)
{
    QStringList filters = fileFilter.split(';', Qt::SkipEmptyParts);
    for (QString &f : filters) {
        f = f.trimmed();
    }
    if (filters.isEmpty()) {
        filters << "*";
    }
    return filters;
}

constexpr qint64 kChunkSize = 1024 * 1024; // 1MB chunks
// Each chunk reads this far into the next, so a match across the boundary
// is found whole; it is reported by the chunk it starts in.
constexpr qint64 kChunkOverlap = 4096;

// The large-file search's state across chunks.
struct ChunkScan {
    const QRegularExpression &regex;
    const QString &filePath;
    qint64 fileSize;
    qint64 lineNum = 1;
    qint64 lastMatchEnd = 0;
};

SearchResult chunkResult(const ChunkScan &scan, const QString &chunk, const QRegularExpressionMatch &match)
{
    int matchPos = match.capturedStart();
    int localLine = chunk.left(matchPos).count('\n');

    SearchResult result;
    result.filePath = scan.filePath;
    result.line = static_cast<int>(scan.lineNum + localLine);
    result.column = matchPos;
    result.length = match.capturedLength();

    // Extract the line text around the match
    int lineBegin = chunk.lastIndexOf('\n', matchPos) + 1;
    int lineEnd = chunk.indexOf('\n', matchPos);
    if (lineEnd < 0) lineEnd = chunk.length();
    result.lineText = chunk.mid(lineBegin, lineEnd - lineBegin);
    return result;
}

// Calls report for each match of the chunk at `offset` that this chunk owns.
template <typename F>
void forEachChunkMatch(ChunkScan &scan, const QString &chunk, qint64 offset, F report)
{
    QRegularExpressionMatchIterator it = scan.regex.globalMatch(chunk);
    while (it.hasNext()) {
        QRegularExpressionMatch match = it.next();
        qint64 absolutePos = offset + match.capturedStart();

        // Skip if this match was already reported in previous chunk's overlap
        if (absolutePos < scan.lastMatchEnd) continue;
        // Skip matches that start in the overlap zone of next chunk
        if (match.capturedStart() >= kChunkSize && offset + kChunkSize < scan.fileSize) continue;

        scan.lastMatchEnd = absolutePos + match.capturedLength();
        report(chunkResult(scan, chunk, match));
    }
}

} // namespace

void SearchEngine::findInFiles(const FileSearch &search)
{
    if (search.pattern.isEmpty()) {
        emit fileSearchFinished(0, 0);
        return;
    }

    QRegularExpression regex = buildRegex(search.pattern, search.options);
    if (!regex.isValid()) {
        emit fileSearchFinished(0, 0);
        return;
    }

    QDirIterator::IteratorFlags flags = QDirIterator::NoIteratorFlags;
    if (search.recursive) flags |= QDirIterator::Subdirectories;

    QDir::Filters dirFilters = QDir::Files | QDir::Readable;
    if (search.includeHidden) dirFilters |= QDir::Hidden;

    int totalHits = 0;
    int totalFiles = 0;

    QDirIterator dirIt(search.directory, nameFilters(search.fileFilter), dirFilters, flags);

    while (dirIt.hasNext()) {
        QString filePath = dirIt.next();
        emit fileSearchProgress(filePath);

        QFile file(filePath);
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) continue;

        QTextStream stream(&file);
        QString content = stream.readAll();
        file.close();

        QVector<SearchResult> results = findAll(content, search.pattern, search.options);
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

    const int totalHits = scanMappedFile(data, fileSize, filePath, regex);

    file.unmap(data);
    file.close();
    emit largeFileSearchFinished(totalHits);
}

int SearchEngine::scanMappedFile(const uchar *data, qint64 fileSize, const QString &filePath,
                                 const QRegularExpression &regex)
{
    ChunkScan scan{regex, filePath, fileSize};
    int totalHits = 0;
    for (qint64 offset = 0; offset < fileSize; ) {
        qint64 chunkEnd = qMin(offset + kChunkSize + kChunkOverlap, fileSize);
        qint64 chunkLen = chunkEnd - offset;

        QString chunk = QString::fromUtf8(
            reinterpret_cast<const char *>(data + offset),
            static_cast<int>(chunkLen));

        forEachChunkMatch(scan, chunk, offset, [this, &totalHits](const SearchResult &result) {
            emit largeFileSearchResult(result);
            totalHits++;
        });

        // Count newlines only in non-overlapping portion
        qint64 countEnd = qMin(offset + kChunkSize, fileSize);
        for (qint64 i = offset; i < countEnd; ++i) {
            if (data[i] == '\n') scan.lineNum++;
        }

        int pct = static_cast<int>(offset * 100 / fileSize);
        emit largeFileSearchProgress(pct);

        offset += kChunkSize; // advance by kChunkSize, not chunkEnd
    }
    return totalHits;
}
