// D4b characterization: SearchEngine's Find Next, the replacement functions,
// Find in Files and the large-file search, as master produced them before the
// D4 refactor split those functions and gave the six-parameter ones a request
// struct. Plain, Extended and Regex modes; case, whole word, wrap, backwards.
#include "test_d4b.h"

#include "core/searchengine.h"

#include <QDir>
#include <QFile>

namespace {

using Opts = SearchEngine::Options;

// Latin, a CRLF line, punctuation edges for whole word, and Arabic with harakat.
const QString kText = QStringLiteral(
    "Hello world\nhello World foo_bar\nfoo.bar foo..\r\n"
    "\u0627\u0644\u0643\u062a\u0627\u0628\u064f word\nend Hello");

QString modeName(SearchEngine::Mode mode)
{
    return mode == SearchEngine::Regex ? QStringLiteral("regex")
           : mode == SearchEngine::Extended ? QStringLiteral("ext") : QStringLiteral("plain");
}

QString optsLabel(const Opts &o)
{
    return QStringLiteral("%1 case=%2 word=%3 wrap=%4 back=%5")
        .arg(modeName(o.mode))
        .arg(o.caseSensitive).arg(o.wholeWord).arg(o.wrapAround).arg(o.searchBackward);
}

QString escaped(QString s)
{
    return s.replace(QLatin1Char('\r'), QLatin1String("\\r")).replace(QLatin1Char('\n'), QLatin1String("\\n"))
        .replace(QLatin1Char('\t'), QLatin1String("\\t"));
}

QString resultText(const SearchResult &r)
{
    return QStringLiteral("%1:%2+%3 [%4]").arg(r.line).arg(r.column).arg(r.length).arg(escaped(r.lineText));
}

struct Case {
    const char *pattern;
    SearchEngine::Mode mode;
};

const Case kFindCases[] = {
    {"hello", SearchEngine::Normal}, {"foo", SearchEngine::Normal}, {"foo.", SearchEngine::Normal},
    {"o\\r\\n", SearchEngine::Extended}, {"o\\w", SearchEngine::Regex}, {"^h\\w+", SearchEngine::Regex},
    {"\\w+$", SearchEngine::Regex}, {"l+", SearchEngine::Regex}, {"\u0627\u0644\u0643\u062a\u0627\u0628", SearchEngine::Normal},
    {"zzz", SearchEngine::Normal}, {"(", SearchEngine::Regex}, {"", SearchEngine::Normal},
};

QString findNextDump()
{
    SearchEngine engine;
    QStringList out;
    const int froms[] = {0, 13, 40, int(kText.size())};
    for (const Case &c : kFindCases) {
        for (int flags = 0; flags < 16; ++flags) {
            Opts o;
            o.mode = c.mode;
            o.caseSensitive = flags & 1;
            o.wholeWord = flags & 2;
            o.wrapAround = flags & 4;
            o.searchBackward = flags & 8;
            QStringList hits;
            for (int from : froms)
                hits << resultText(engine.findNext(kText, from, QString::fromUtf8(c.pattern), o));
            out << QStringLiteral("%1 | %2 | %3").arg(QString::fromUtf8(c.pattern), optsLabel(o), hits.join(" ; "));
        }
    }
    return out.join(QLatin1Char('\n')) + QLatin1Char('\n');
}

struct ReplaceCase {
    const char *pattern;
    const char *replacement;
    SearchEngine::Mode mode;
    bool caseSensitive;
    bool wholeWord;
};

const ReplaceCase kReplaceCases[] = {
    {"o", "0", SearchEngine::Normal, false, false},
    {"Hello", "Bye", SearchEngine::Normal, true, false},
    {"foo", "F", SearchEngine::Normal, false, true},
    {"\\n", "\\t|", SearchEngine::Extended, false, false},
    {"(\\w)(o)", "$2${1}\\1$&$$\\n\\q", SearchEngine::Regex, false, false},
    {"^", ">", SearchEngine::Regex, false, false},
    {"(?<=a)|(?=b)", "X", SearchEngine::Regex, false, false},
    {"w(or)ld", "[$1|${10}|$0]", SearchEngine::Regex, true, false},
    {"[", "x", SearchEngine::Regex, false, false},
    {"", "x", SearchEngine::Normal, false, false},
};

QString replacementsText(const QVector<SearchEngine::Replacement> &list)
{
    QStringList parts;
    for (const SearchEngine::Replacement &r : list)
        parts << QStringLiteral("%1+%2=%3").arg(r.start).arg(r.length).arg(escaped(r.text));
    return parts.join(QLatin1Char(','));
}

void dumpReplaceCase(const ReplaceCase &c, QStringList *out)
{
    SearchEngine engine;
    Opts o;
    o.mode = c.mode;
    o.caseSensitive = c.caseSensitive;
    o.wholeWord = c.wholeWord;
    const QString pattern = QString::fromUtf8(c.pattern);
    const QString with = QString::fromUtf8(c.replacement);
    *out << QStringLiteral("== %1 -> %2 | %3").arg(pattern, with, optsLabel(o));
    *out << QStringLiteral("text: %1").arg(escaped(engine.replaceInText(kText, pattern, with, o)));
    const QPair<int, int> ranges[] = {{0, int(kText.size())}, {6, 30}, {12, 12}, {13, 17}};
    for (const auto &[from, to] : ranges) {
        *out << QStringLiteral("range %1-%2: %3").arg(from).arg(to)
                    .arg(escaped(engine.replaceInRange(kText, from, to, pattern, with, o)));
        *out << QStringLiteral("list %1-%2: %3").arg(from).arg(to)
                    .arg(replacementsText(engine.replacements(kText, from, to, pattern, with, o)));
        *out << QStringLiteral("count %1-%2: %3").arg(from).arg(to).arg(engine.matchCountIn(kText, from, to, pattern, o));
    }
    const QPair<int, int> spans[] = {{0, 5}, {0, 1}, {4, 6}, {6, 11}, {7, 9}, {12, 12}, {-1, 2}, {3, 2}, {60, 999}};
    QStringList at;
    for (const auto &[start, end] : spans) {
        const std::optional<QString> r = engine.replacementAt(kText, start, end, pattern, with, o);
        at << QStringLiteral("%1-%2=%3").arg(start).arg(end).arg(r ? escaped(*r) : QStringLiteral("none"));
    }
    *out << QStringLiteral("at: %1").arg(at.join(QLatin1Char(',')));
}

// Collects every signal of a Find in Files run. Results and progress are
// sorted: QDirIterator's order follows the file system, not the names.
struct FileRun {
    QStringList progress;
    QStringList results;
    QString finished;
};

FileRun runFindInFiles(const QString &root, const QString &dir, const QString &pattern, const QString &filter,
                       const Opts &o, bool recursive, bool hidden)
{
    FileRun run;
    SearchEngine engine;
    const auto relative = [&root](const QString &path) { return QDir(root).relativeFilePath(path); };
    QObject::connect(&engine, &SearchEngine::fileSearchProgress, [&](const QString &file) {
        run.progress << relative(file);
    });
    QObject::connect(&engine, &SearchEngine::fileSearchResult, [&](const SearchResult &r) {
        run.results << relative(r.filePath) + QLatin1Char(' ') + resultText(r);
    });
    QObject::connect(&engine, &SearchEngine::fileSearchFinished, [&](int hits, int files) {
        run.finished += QStringLiteral("finished %1 hits in %2 files;").arg(hits).arg(files);
    });
    engine.findInFiles(dir, pattern, filter, o, recursive, hidden);
    run.progress.sort();
    run.results.sort();
    return run;
}

bool writeTree(const QString &root)
{
    const QPair<const char *, const char *> files[] = {
        {"a.txt", "needle one\nno\nNeedle two\n"}, {"b.cpp", "int needle = 1;\nneedles\n"},
        {"sub/c.txt", "needle\n"}, {"sub/.hidden.txt", "needle hidden\n"},
        {".hid/d.txt", "needle in hidden dir\n"}, {"e.md", "nothing\r\nneedle\r\n"},
        {"sub/deep/f.TXT", "x needle\n"},
    };
    for (const auto &[name, content] : files) {
        const QString path = root + QLatin1Char('/') + QLatin1String(name);
        if (!QDir().mkpath(QFileInfo(path).absolutePath()) || !regression::writeBytes(path, content))
            return false;
    }
    return true;
}

// A file over two 1 MB chunks, with marks at the start, straddling the first
// chunk boundary, inside the 4 KB overlap, at the second boundary and at the
// end, and a multi-byte character split by the second boundary.
QByteArray largeFileBytes()
{
    constexpr int kChunk = 1024 * 1024;
    QByteArray line(99, 'x');
    line.append('\n');
    QByteArray bytes = line.repeated(23000);
    const auto put = [&bytes](int at, const QByteArray &mark) { bytes.replace(at, mark.size(), mark); };
    put(0, "NEEDLE-a");
    put(50, "needle-b ");
    put(kChunk - 4, "NEEDLE-c");
    put(kChunk + 100, "NEEDLE-d");
    put(kChunk + 4090, "NEEDLE-e");
    put(2 * kChunk - 1, "\xd9\x83NEEDLE-f");
    put(bytes.size() - 9, "NEEDLE-g\n");
    return bytes;
}

} // namespace

class TestD4bSearch : public QObject
{
    Q_OBJECT

private slots:
    void findNextMatchesSnapshot()
    {
        D4B_COMPARE_SNAPSHOT(findNextDump(), QStringLiteral("search_findnext.txt"));
    }

    void replacementsMatchSnapshot()
    {
        QStringList out;
        for (const ReplaceCase &c : kReplaceCases)
            dumpReplaceCase(c, &out);
        D4B_COMPARE_SNAPSHOT(out.join(QLatin1Char('\n')) + QLatin1Char('\n'), QStringLiteral("search_replace.txt"));
    }

    void findInFilesMatchesSnapshot()
    {
        regression::TempDir dir;
        QVERIFY(dir.isValid() && writeTree(dir.path()));
        const QString root = dir.path();
        Opts plain;
        Opts exact;
        exact.caseSensitive = true;
        exact.wholeWord = true;
        Opts regex;
        regex.mode = SearchEngine::Regex;
        struct Call { QString label, dir, pattern, filter; Opts o; bool recursive, hidden; };
        const Call calls[] = {
            {"txt recursive", root, "needle", "*.txt", plain, true, false},
            {"all top level", root, "needle", "", plain, false, false},
            {"two filters hidden", root, "needle", " *.txt ; *.cpp ;", plain, true, true},
            {"exact word", root, "Needle", "*", exact, true, true},
            {"regex", root, "ne+dle\\s\\w+", "*.*", regex, true, false},
            {"empty pattern", root, "", "*", plain, true, false},
            {"invalid regex", root, "(", "*", regex, true, false},
            {"missing dir", root + "/nope", "needle", "*", plain, true, false},
        };
        QStringList out;
        for (const Call &c : calls) {
            const FileRun run = runFindInFiles(root, c.dir, c.pattern, c.filter, c.o, c.recursive, c.hidden);
            out << "== " + c.label << run.progress << run.results << run.finished;
        }
        D4B_COMPARE_SNAPSHOT(out.join(QLatin1Char('\n')) + QLatin1Char('\n'), QStringLiteral("search_files.txt"));
    }

    void largeFileSearchMatchesSnapshot()
    {
        regression::TempDir dir;
        const QString big = dir.filePath("big.log");
        const QString empty = dir.filePath("empty.log");
        QVERIFY(regression::writeBytes(big, largeFileBytes()) && regression::writeBytes(empty, QByteArray()));
        Opts plain;
        Opts exact;
        exact.caseSensitive = true;
        exact.wholeWord = true;
        Opts regex;
        regex.mode = SearchEngine::Regex;
        struct Call { QString label, path, pattern; Opts o; };
        const Call calls[] = {
            {"plain", big, "needle", plain}, {"regex", big, "NEEDLE-\\w+", regex},
            {"exact word", big, "NEEDLE", exact}, {"no hit", big, "absent", plain},
            {"empty pattern", big, "", plain}, {"invalid regex", big, "[", regex},
            {"empty file", empty, "x", plain}, {"missing file", dir.filePath("nope"), "x", plain},
        };
        QStringList out;
        for (const Call &c : calls) {
            SearchEngine engine;
            QStringList progress;
            out << "== " + c.label;
            QObject::connect(&engine, &SearchEngine::largeFileSearchResult, [&](const SearchResult &r) {
                out << QFileInfo(r.filePath).fileName() + QLatin1Char(' ') + resultText(r);
            });
            QObject::connect(&engine, &SearchEngine::largeFileSearchProgress,
                             [&](int pct) { progress << QString::number(pct); });
            QObject::connect(&engine, &SearchEngine::largeFileSearchFinished,
                             [&](int hits) { out << QStringLiteral("finished %1").arg(hits); });
            engine.searchLargeFile(c.path, c.pattern, c.o);
            out << "progress " + progress.join(QLatin1Char(','));
        }
        D4B_COMPARE_SNAPSHOT(out.join(QLatin1Char('\n')) + QLatin1Char('\n'), QStringLiteral("search_largefile.txt"));
    }
};

PRIMEEDIT_REGRESSION_MAIN(TestD4bSearch)
#include "test_d4b_search.moc"
