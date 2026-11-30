// Function List entries for C, C++ and Java: definitions only. The patterns
// counted indentation as a return type and needed no body, so control
// statements (if, while, for) and calls such as std::sort(...) were listed.
#include "support.h"

#include "ui/editor.h"
#include "ui/functionlist.h"
#include "ui/mainwindow.h"

#include <QStandardItemModel>
#include <QTreeView>
#include <QtTest>

namespace {

struct Entry {
    QString name;
    int line;
};

// Names and 1-based lines the panel lists for the file, opened in a window.
QList<Entry> listedFunctions(const QString &fileName, const QByteArray &bytes)
{
    regression::TempDir tmp;
    const QString path = tmp.filePath(fileName);
    if (!regression::writeBytes(path, bytes)) return {};
    MainWindow mw;
    if (!mw.openFile(path)) return {};
    auto *panel = mw.findChild<FunctionListPanel *>();
    if (!panel) return {};
    panel->setEditor(mw.currentEditor());
    QAbstractItemModel *model = panel->findChild<QTreeView *>()->model();
    QList<Entry> entries;
    for (int row = 0; row < model->rowCount(); ++row) {
        const QModelIndex index = model->index(row, 0);
        entries.append({index.data().toString(), index.data(Qt::UserRole).toInt()});
    }
    return entries;
}

QStringList names(const QList<Entry> &entries)
{
    QStringList out;
    for (const Entry &e : entries) out << e.name;
    return out;
}

const char kWordCount[] =
    "// word_count.cpp\n"
    "#include <map>\n"
    "\n"
    "struct WordCount {\n"
    "    std::string word;\n"
    "    int count = 0;\n"
    "};\n"
    "\n"
    "std::string normalise(std::string word)\n"
    "{\n"
    "    std::transform(word.begin(), word.end(), word.begin(),\n"
    "                   [](unsigned char c) { return std::tolower(c); });\n"
    "    const auto isPunct = [](unsigned char c) { return std::ispunct(c); };\n"
    "    while (!word.empty() && isPunct(word.back()))\n"
    "        word.pop_back();\n"
    "    return word;\n"
    "}\n"
    "\n"
    "std::map<std::string, int> countWords(std::istream &in)\n"
    "{\n"
    "    std::map<std::string, int> counts;\n"
    "    while (in >> word) {\n"
    "        if (!word.empty())\n"
    "            ++counts[word];\n"
    "    }\n"
    "    return counts;\n"
    "}\n"
    "\n"
    "std::vector<WordCount> topWords(const std::map<std::string, int> &counts, size_t limit)\n"
    "{\n"
    "    for (const auto &[word, count] : counts)\n"
    "        words.push_back({word, count});\n"
    "    std::sort(words.begin(), words.end(),\n"
    "              [](const WordCount &a, const WordCount &b) { return a.count > b.count; });\n"
    "    return words;\n"
    "}\n"
    "\n"
    "int main(int argc, char **argv)\n"
    "{\n"
    "    if (argc < 2) {\n"
    "        return 1;\n"
    "    }\n"
    "    switch (argc) { default: break; }\n"
    "    return 0;\n"
    "}\n";

} // namespace

class TestFunctionList : public QObject
{
    Q_OBJECT

private slots:
    void cppListsDefinitionsNotStatementsOrCalls();
    void cppDefinitionForms();
    void cppDeclarationsAndStatementsAreNotListed();
    void cDefinitionsOnly();
    void javaMethodsOnly();
};

// The README sample: four functions, and neither while/if/for/switch nor the
// std::transform / std::sort calls.
void TestFunctionList::cppListsDefinitionsNotStatementsOrCalls()
{
    const QList<Entry> entries = listedFunctions(QStringLiteral("word_count.cpp"), kWordCount);
    QCOMPARE(names(entries),
             (QStringList{QStringLiteral("normalise"), QStringLiteral("countWords"),
                          QStringLiteral("topWords"), QStringLiteral("main")}));
    QCOMPARE(entries.at(0).line, 9);
    QCOMPARE(entries.at(3).line, 38);
}

// Allman and K&R braces, a const member with a reference return type,
// qualified constructor and destructor, an initialiser list, a template, a
// pointer return, parameters over several lines and an inline class member.
void TestFunctionList::cppDefinitionForms()
{
    const QByteArray text =
        "int alpha(int x) {\n"
        "    return x;\n"
        "}\n"
        "const QString &Widget::label() const\n"
        "{\n"
        "    return m_label;\n"
        "}\n"
        "Widget::Widget(int a) : m_a(a), m_b{a}\n"
        "{\n"
        "}\n"
        "Widget::~Widget()\n"
        "{\n"
        "}\n"
        "template <typename T>\n"
        "static T maxOf(const T &a,\n"
        "               const T &b)\n"
        "{\n"
        "    return a < b ? b : a;\n"
        "}\n"
        "char *copyName(const char *src) noexcept\n"
        "{\n"
        "    return nullptr;\n"
        "}\n"
        "class Box {\n"
        "public:\n"
        "    int size() const { return n; }\n"
        "};\n";
    QCOMPARE(names(listedFunctions(QStringLiteral("forms.cpp"), text)),
             (QStringList{QStringLiteral("alpha"), QStringLiteral("Widget::label"),
                          QStringLiteral("Widget::Widget"), QStringLiteral("Widget::~Widget"),
                          QStringLiteral("maxOf"), QStringLiteral("copyName"),
                          QStringLiteral("size")}));
}

// Prototypes end in ';' and are not definitions (as in Notepad++). Statements
// that look like "word name(" are not definitions either.
void TestFunctionList::cppDeclarationsAndStatementsAreNotListed()
{
    const QByteArray text =
        "int declared(int x);\n"
        "void run()\n"
        "{\n"
        "    return compute(1,\n"
        "                   2);\n"
        "    else if (x) {\n"
        "    }\n"
        "    delete make(x);\n"
        "    throw Error(\"x\");\n"
        "    emit changed(x);\n"
        "    std::vector<int> v(10);\n"
        "    QString text = toUpper(x);\n"
        "    catch (const std::exception &e) {\n"
        "    }\n"
        "}\n";
    QCOMPARE(names(listedFunctions(QStringLiteral("decl.cpp"), text)),
             QStringList{QStringLiteral("run")});
}

void TestFunctionList::cDefinitionsOnly()
{
    const QByteArray text =
        "#include <stdio.h>\n"
        "static int helper(void);\n"
        "static int helper(void)\n"
        "{\n"
        "    for (int i = 0; i < 3; ++i)\n"
        "        printf(\"%d\\n\",\n"
        "               i);\n"
        "    while (1) {\n"
        "        if (done()) break;\n"
        "    }\n"
        "    return 0;\n"
        "}\n"
        "int main(void) {\n"
        "    return helper();\n"
        "}\n";
    QCOMPARE(names(listedFunctions(QStringLiteral("prog.c"), text)),
             (QStringList{QStringLiteral("helper"), QStringLiteral("main")}));
}

void TestFunctionList::javaMethodsOnly()
{
    const QByteArray text =
        "public class Counter {\n"
        "    private int count;\n"
        "    public Counter(int start) {\n"
        "        this.count = start;\n"
        "    }\n"
        "    public synchronized void add(int n)\n"
        "    {\n"
        "        if (n > 0) {\n"
        "            for (int i = 0; i < n; i++) {\n"
        "                System.out.println(\"tick \"\n"
        "                                   + i);\n"
        "            }\n"
        "        }\n"
        "        synchronized (this) {\n"
        "            count += n;\n"
        "        }\n"
        "    }\n"
        "    public static List<String> names(Map<String, Integer> m) throws IOException {\n"
        "        return new ArrayList<>(m.keySet());\n"
        "    }\n"
        "    abstract void later();\n"
        "}\n";
    QCOMPARE(names(listedFunctions(QStringLiteral("Counter.java"), text)),
             (QStringList{QStringLiteral("Counter"), QStringLiteral("add"),
                          QStringLiteral("names")}));
}

PRIMEEDIT_REGRESSION_MAIN(TestFunctionList)

#include "test_function_list.moc"
