#ifndef SEARCHENGINE_H
#define SEARCHENGINE_H

#include <QObject>
#include <QString>
#include <QRegularExpression>
#include <QVector>

#include <optional>

struct SearchResult {
    QString filePath;   // empty for current document
    int line = 0;       // 1-based
    int column = 0;     // 0-based
    int length = 0;     // match length
    QString lineText;   // full line content
};

class SearchEngine : public QObject
{
    Q_OBJECT
public:
    enum Mode { Normal, Extended, Regex };

    struct Options {
        Mode mode = Normal;
        bool caseSensitive = false;
        bool wholeWord = false;
        bool wrapAround = true;
        bool dotMatchesNewline = false;
        bool searchBackward = false;
    };

    // What a replace looks for and puts in its place: the replacement is
    // expanded per options.mode (see replacementFor).
    struct ReplaceRequest {
        QString pattern;
        QString replacement;
        Options options;
    };

    // Find in Files: the folder searched, the pattern, and the file name
    // filter ("*.cpp;*.h"; empty means every file).
    struct FileSearch {
        QString directory;
        QString pattern;
        QString fileFilter;
        Options options;
        bool recursive = false;
        bool includeHidden = false;
    };

    // A match as UTF-16 offsets into the searched text; start < 0 when none.
    struct Match {
        int start = -1;
        int length = 0;
    };

    explicit SearchEngine(QObject *parent = nullptr);

    // Single document search
    QVector<SearchResult> findAll(const QString &text, const QString &pattern, const Options &opts);
    SearchResult findNext(const QString &text, int fromPos, const QString &pattern, const Options &opts);
    int matchCount(const QString &text, const QString &pattern, const Options &opts);
    // Find Next: the first match at or after fromPos, or with searchBackward
    // the last one starting before it; wraps when opts.wrapAround.
    Match findMatch(const QString &text, int fromPos, const QString &pattern, const Options &opts) const;

    // Replace
    QString replaceInText(const QString &text, const QString &pattern,
                         const QString &replacement, const Options &opts);
    // "In selection": the matches that lie inside text[from, to), searched in
    // the whole text so ^, $ and lookarounds see what surrounds the range.
    int matchCountIn(const QString &text, int from, int to, const QString &pattern, const Options &opts) const;
    // text[from, to) with those matches replaced.
    QString replaceInRange(const QString &text, int from, int to, const ReplaceRequest &request) const;
    // Single Replace: when text[start, end) is exactly a match (searched in
    // place, so ^ and lookbehind see the text around it), what it is
    // replaced with; nullopt when it is not a match.
    std::optional<QString> replacementAt(const QString &text, int start, int end,
                                         const ReplaceRequest &request) const;

    // Replace All, match by match: the matches replaceInRange replaces, each
    // as its UTF-16 range in text and the text that replaces it, in order.
    // Applying them gives exactly what replaceInRange returns.
    struct Replacement {
        int start = 0;
        int length = 0;
        QString text;
    };
    QVector<Replacement> replacements(const QString &text, int from, int to,
                                      const ReplaceRequest &request) const;

    // Find in files
    void findInFiles(const FileSearch &search);

    // Large file search (runs on memory-mapped data)
    void searchLargeFile(const QString &filePath, const QString &pattern,
                         const Options &opts);

    // Utility
    static QString expandEscapes(const QString &text);
    // Notepad++'s regex replacement syntax: $N, ${N}, $& and \N insert a
    // group ($0 and \0 the whole match); \n, \r and \t are control
    // characters; $$ is '$' and any other \c is c.
    static QString expandReplacement(const QRegularExpressionMatch &match, const QString &replacement);
    // What one match is replaced with: expanded in Regex mode, escapes
    // expanded in Extended mode, literal in Normal mode.
    static QString replacementFor(const QRegularExpressionMatch &match, const QString &replacement, Mode mode);
    // Why a Regex-mode pattern does not compile, naming the problem and its
    // position; empty when it compiles or the mode is not Regex.
    static QString patternError(const QString &pattern, const Options &opts);

signals:
    void fileSearchResult(const SearchResult &result);
    void fileSearchFinished(int totalHits, int totalFiles);
    void fileSearchProgress(const QString &currentFile);

    void largeFileSearchResult(const SearchResult &result);
    void largeFileSearchFinished(int totalHits);
    void largeFileSearchProgress(int percent);

private:
    static QRegularExpression buildRegex(const QString &pattern, const Options &opts);
    // Emits every match of the mapped file, chunk by chunk, with progress;
    // returns the number of matches.
    int scanMappedFile(const uchar *data, qint64 fileSize, const QString &filePath,
                       const QRegularExpression &regex);
};

#endif
