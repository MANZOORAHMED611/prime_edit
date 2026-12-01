// Word, path and LSP completion, snippets on Tab, and the LSP requests (spec
// 3.7.1 rows 19, 22, 31). The logic is today's; the current word and line are
// read through the facade.
#include "editor.h"
#include "core/document.h"
#include "core/utf8scan.h"
#include "core/lspmanager.h"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <algorithm>

namespace {

struct Snippet {
    const char *languages;  // space-separated language ids, lower case
    const char *trigger;
    const char *expansion;  // \t is one indent level
    const char *detail;
};

const Snippet kSnippets[] = {
    {"c++ cpp c", "for", "for (int i = 0; i < count; ++i) {\n\t\n}", "for loop"},
    {"c++ cpp c", "if", "if (condition) {\n\t\n}", "if statement"},
    {"c++ cpp c", "while", "while (condition) {\n\t\n}", "while loop"},
    {"c++ cpp c", "class", "class Name {\npublic:\n\tName();\n\t~Name();\n\nprivate:\n\t\n};", "class template"},
    {"c++ cpp c", "switch", "switch (expr) {\ncase value:\n\tbreak;\ndefault:\n\tbreak;\n}", "switch statement"},
    {"c++ cpp c", "main", "int main(int argc, char *argv[]) {\n\t\n\treturn 0;\n}", "main function"},
    {"python", "def", "def function_name(args):\n\t\"\"\"Docstring.\"\"\"\n\tpass", "function"},
    {"python", "class", "class ClassName:\n\tdef __init__(self):\n\t\tpass", "class template"},
    {"python", "for", "for item in iterable:\n\tpass", "for loop"},
    {"python", "with", "with open(filename, 'r') as f:\n\tpass", "with statement"},
    {"python", "try", "try:\n\tpass\nexcept Exception as e:\n\tpass", "try/except"},
    {"python", "ifmain", "if __name__ == '__main__':\n\tmain()", "if main guard"},
    {"javascript js", "fn", "function name() {\n\t\n}", "function"},
    {"javascript js", "afn", "const name = (args) => {\n\t\n};", "arrow function"},
    {"javascript js", "for", "for (let i = 0; i < count; i++) {\n\t\n}", "for loop"},
    {"javascript js", "foreach", "array.forEach((item) => {\n\t\n});", "forEach"},
    {"javascript js typescript ts", "class", "class Name {\n\tconstructor() {\n\t\t\n\t}\n}", "class template"},
    {"javascript js", "try", "try {\n\t\n} catch (error) {\n\t\n}", "try/catch"},
    {"typescript ts", "fn", "function name(): void {\n\t\n}", "function"},
    {"typescript ts", "afn", "const name = (args: type): ReturnType => {\n\t\n};", "arrow function"},
    {"typescript ts", "interface", "interface Name {\n\t\n}", "interface"},
    {"typescript ts", "for", "for (let i = 0; i < count; i++) {\n\t\n}", "for loop"},
    {"typescript ts", "try", "try {\n\t\n} catch (error: unknown) {\n\t\n}", "try/catch"},
    {"rust", "fn", "fn name() {\n\t\n}", "function"},
    {"rust", "struct", "struct Name {\n\t\n}", "struct"},
    {"rust", "impl", "impl Name {\n\t\n}", "impl block"},
    {"rust", "match", "match value {\n\t_ => {},\n}", "match expression"},
    {"go", "fn", "func name() {\n\t\n}", "function"},
    {"go", "struct", "type Name struct {\n\t\n}", "struct"},
    {"go", "for", "for i := 0; i < count; i++ {\n\t\n}", "for loop"},
    {"go", "iferr", "if err != nil {\n\treturn err\n}", "error check"},
    {"java", "class", "public class Name {\n\t\n}", "class"},
    {"java", "main", "public static void main(String[] args) {\n\t\n}", "main method"},
    {"java", "for", "for (int i = 0; i < count; i++) {\n\t\n}", "for loop"},
    {"java", "try", "try {\n\t\n} catch (Exception e) {\n\t\n}", "try/catch"},
};

bool snippetFor(const Snippet &s, const QString &lang)
{
    return QString::fromLatin1(s.languages).split(QLatin1Char(' ')).contains(lang);
}

// Where the string the caret is in starts (just after its opening quote), or
// -1 when the caret is not inside a quoted string on this line.
int openQuoteStart(const QString &line, int column)
{
    int quoteStart = -1;
    QChar quote;
    for (int i = 0; i < column && i < line.size(); ++i) {
        const QChar ch = line.at(i);
        if (ch != QLatin1Char('"') && ch != QLatin1Char('\''))
            continue;
        if (quoteStart < 0) {
            quoteStart = i + 1;
            quote = ch;
        } else if (ch == quote) {
            quoteStart = -1;
        }
    }
    return quoteStart;
}

// Quoted text that gatherCompletions completes as a file path.
bool isCompletablePath(const QString &text)
{
    return text.startsWith(QLatin1Char('/')) || text.startsWith(QLatin1String("./"))
        || text.startsWith(QLatin1String("../")) || text.startsWith(QLatin1String("~/"));
}

// The column just after the last '/' of the path the caret is in, or -1 when
// the caret is not in one. A path is what path completion reads: the whole
// quoted text before the caret, when isCompletablePath accepts it (it may hold
// spaces). Anywhere else, including other strings, there is no segment: a '/'
// of a division, a comment or a URL is not part of the word being completed.
int pathSegmentStart(const QString &line, int column)
{
    const int quoteStart = openQuoteStart(line, column);
    if (quoteStart < 0)
        return -1;
    const QString text = line.mid(quoteStart, column - quoteStart);
    if (!isCompletablePath(text))
        return -1;
    return quoteStart + int(text.lastIndexOf(QLatin1Char('/'))) + 1;
}

} // namespace

// The word ending at the caret, as QTextCursor::StartOfWord gave it.
QString Editor::wordBeforeCaret(int *start) const
{
    const sptr_t caret = caretPos();
    const sptr_t from = send(SCI_WORDSTARTPOSITION, caret, 1);
    if (start)
        *start = utf16Pos(from);
    return Utf8Scan::toQString(bytesInRange(from, caret));
}

void Editor::triggerCompletion()
{
    const QString prefix = wordBeforeCaret(nullptr);
    const QVector<SimpleCompletionItem> items = prefix.size() < 2 ? QVector<SimpleCompletionItem>()
                                                                   : gatherCompletions(prefix);
    if (items.isEmpty()) {
        if (m_completionPopup)
            m_completionPopup->hide();
        return;
    }
    ensureCompletionPopup();
    m_completionPopup->setSimpleCompletions(items);
    showPopupAtCaret();
}

void Editor::ensureCompletionPopup()
{
    if (m_completionPopup)
        return;
    m_completionPopup = new CompletionPopup(this);
    connect(m_completionPopup, &CompletionPopup::completionSelected, this, &Editor::insertCompletion);
}

void Editor::showPopupAtCaret()
{
    const QRect rect = caretRect();
    m_completionPopup->showAtPosition(viewport()->mapToGlobal(rect.bottomLeft()));
}

// Replaces the word before the caret or, in a quoted path, the segment after
// its last '/' (a segment may hold '-', '.' or spaces, which end a word).
void Editor::insertCompletion(const QString &completion)
{
    int start = 0;
    wordBeforeCaret(&start);
    const int caret = cursorPosition();
    const int column = currentColumn() - 1;
    const int segment = pathSegmentStart(lineText(currentLine()), column);
    if (segment >= 0)
        start = caret - column + segment;
    replaceRange(start, caret, completion, false);
}

void Editor::showLSPCompletions(const QVector<CompletionItem> &items)
{
    if (items.isEmpty())
        return;
    ensureCompletionPopup();
    m_completionPopup->setCompletions(items);
    showPopupAtCaret();
}

QVector<SimpleCompletionItem> Editor::gatherCompletions(const QString &prefix)
{
    const QString line = lineText(currentLine());
    const int column = currentColumn() - 1;
    const int quoteStart = openQuoteStart(line, column);
    if (quoteStart >= 0) {
        const QString path = line.mid(quoteStart, column - quoteStart);
        if (isCompletablePath(path)) {
            const QVector<SimpleCompletionItem> paths = gatherPathCompletions(path);
            if (!paths.isEmpty())
                return paths;
        }
    }
    QSet<QString> seen;
    QVector<SimpleCompletionItem> results;
    for (const SimpleCompletionItem &snip : getSnippetsForLanguage(language())) {
        if (fuzzyMatchScore(snip.label, prefix) > 0 && !seen.contains(snip.label)) {
            seen.insert(snip.label);
            results.append(snip);
        }
    }
    results += gatherWordCompletions(prefix, seen);
    if (results.size() > 50)
        results.resize(50);
    return results;
}

// Words of the document, best fuzzy score first, up to 50 in all.
QVector<SimpleCompletionItem> Editor::gatherWordCompletions(const QString &prefix, QSet<QString> &seen)
{
    struct Scored { SimpleCompletionItem item; int score; };
    QVector<Scored> scored;
    static const QRegularExpression wordRe(QStringLiteral("\\b([A-Za-z_]\\w{2,})\\b"));
    QRegularExpressionMatchIterator it = wordRe.globalMatch(rawText());
    while (it.hasNext()) {
        const QString word = it.next().captured(1);
        if (word == prefix || seen.contains(word))
            continue;
        const int score = fuzzyMatchScore(word, prefix);
        if (score <= 0)
            continue;
        seen.insert(word);
        SimpleCompletionItem item;
        item.label = word;
        item.kind = SimpleCompletionItem::Word;
        scored.append({item, score});
    }
    std::stable_sort(scored.begin(), scored.end(), [](const Scored &a, const Scored &b) { return a.score > b.score; });
    QVector<SimpleCompletionItem> words;
    for (const Scored &s : scored) {
        if (words.size() >= 50)
            break;
        words.append(s.item);
    }
    return words;
}

int Editor::fuzzyMatchScore(const QString &candidate, const QString &pattern)
{
    if (pattern.isEmpty() || candidate.isEmpty())
        return 0;
    const QString cand = candidate.toLower();
    const QString pat = pattern.toLower();
    int score = 0;
    int patIdx = 0;
    int prev = -1;
    for (int i = 0; i < cand.size() && patIdx < pat.size(); ++i) {
        if (cand[i] != pat[patIdx])
            continue;
        score += 1 + (prev == i - 1 ? 3 : 0);
        if (i == 0) {
            score += 5;
        } else {
            const QChar before = candidate[i - 1];
            if (before == QLatin1Char('_') || before == QLatin1Char('-') || before == QLatin1Char('.'))
                score += 3;
            else if (candidate[i].isUpper() && before.isLower())
                score += 3;
        }
        if (candidate[i] == pattern[patIdx])
            score += 1;
        prev = i;
        ++patIdx;
    }
    if (patIdx < pat.size())
        return 0;
    return cand.startsWith(pat) ? score + 10 : score;
}

QVector<SimpleCompletionItem> Editor::gatherPathCompletions(const QString &prefix)
{
    QVector<SimpleCompletionItem> results;
    QString expanded = prefix;
    if (expanded.startsWith(QLatin1String("~/")))
        expanded = QDir::homePath() + expanded.mid(1);
    const bool isDir = expanded.endsWith(QLatin1Char('/'));
    const QFileInfo fi(expanded);
    const QDir dir(isDir ? expanded : fi.path());
    const QString filePrefix = isDir ? QString() : fi.fileName();
    if (!dir.exists())
        return results;
    const QFileInfoList entries = dir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot, QDir::DirsFirst | QDir::Name);
    for (const QFileInfo &entry : entries) {
        if (!filePrefix.isEmpty() && !entry.fileName().startsWith(filePrefix, Qt::CaseInsensitive))
            continue;
        SimpleCompletionItem item;
        item.label = entry.isDir() ? entry.fileName() + QLatin1Char('/') : entry.fileName();
        item.detail = entry.isDir() ? tr("Directory") : tr("File");
        item.kind = SimpleCompletionItem::Path;
        results.append(item);
        if (results.size() >= 30)
            break;
    }
    return results;
}

QVector<SimpleCompletionItem> Editor::getSnippetsForLanguage(const QString &language)
{
    const QString lang = language.toLower();
    QVector<SimpleCompletionItem> snippets;
    for (const Snippet &s : kSnippets) {
        if (!snippetFor(s, lang))
            continue;
        SimpleCompletionItem item;
        item.label = QString::fromLatin1(s.trigger);
        item.detail = QString::fromLatin1(s.detail);
        item.kind = SimpleCompletionItem::Snippet;
        snippets.append(item);
    }
    return snippets;
}

// Tab after a trigger word: the expansion, indented like the current line.
bool Editor::tryExpandSnippet()
{
    int start = 0;
    const QString word = wordBeforeCaret(&start);
    if (word.isEmpty())
        return false;
    const QString lang = language().toLower();
    const Snippet *found = nullptr;
    for (const Snippet &s : kSnippets) {
        if (word == QLatin1String(s.trigger) && snippetFor(s, lang))
            found = &s;
    }
    if (!found)
        return false;
    const QString line = lineText(currentLine());
    int indentLength = 0;
    while (indentLength < line.size() && (line.at(indentLength) == QLatin1Char(' ') || line.at(indentLength) == QLatin1Char('\t')))
        ++indentLength;
    QString expansion = QString::fromLatin1(found->expansion);
    expansion.replace(QLatin1Char('\t'), indentString());
    expansion.replace(QLatin1Char('\n'), QLatin1Char('\n') + line.left(indentLength));
    replaceRange(start, cursorPosition(), expansion, false);
    if (m_completionPopup && m_completionPopup->isVisible())
        m_completionPopup->hide();
    return true;
}

void Editor::requestHover(int line, int character)
{
    if (!m_document)
        return;
    LSPClient *client = LSPManager::instance().clientForDocument(m_document->language(), m_document->filePath());
    if (client && client->isInitialized())
        client->hover(LSPClient::uriFromPath(m_document->filePath()), line, character);
}

void Editor::requestGotoDefinition()
{
    if (!m_document)
        return;
    LSPClient *client = LSPManager::instance().clientForDocument(m_document->language(), m_document->filePath());
    if (client && client->isInitialized())
        client->gotoDefinition(LSPClient::uriFromPath(m_document->filePath()), currentLine() - 1, currentColumn() - 1);
}

void Editor::requestLSPCompletion()
{
    if (!m_document)
        return;
    LSPClient *client = LSPManager::instance().clientForDocument(m_document->language(), m_document->filePath());
    if (client && client->isInitialized())
        client->completion(LSPClient::uriFromPath(m_document->filePath()), currentLine() - 1, currentColumn() - 1);
}
