#include "syntax/lexercatalog.h"

#include "syntax/jsonrulelexer.h"
#include "syntax/themestylemap.h"
#include "ui/theme.h"
#include "utils/settings.h"

#include <ILexer.h>
#include <Lexilla.h>
#include <ScintillaEditBase.h>

#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <iterator>

namespace {

struct NamePair {
    const char *from;
    const char *to;
};

// Names that are not a definition file name, as SyntaxHighlighter mapped them.
const NamePair kAliases[] = {
    {"c++", "cpp"}, {"py", "python"}, {"js", "javascript"}, {"ts", "typescript"},
    {"htm", "html"}, {"yml", "yaml"}, {"md", "markdown"}, {"sh", "bash"},
    {"shell", "bash"}, {"rs", "rust"}, {"cs", "csharp"}, {"c#", "csharp"},
    {"rb", "ruby"}, {"pl", "perl"}, {"ps1", "powershell"}, {"f#", "fsharp"},
    {"vb", "visualbasic"}, {"visual basic", "visualbasic"},
    {"objective-c", "objectivec"}, {"objective-c++", "objectivecpp"},
    {"asm", "assembly"}, {"s", "assembly"}, {"kt", "kotlin"}, {"kts", "kotlin"},
    {"ex", "elixir"}, {"exs", "elixir"}, {"erl", "erlang"}, {"hs", "haskell"},
    {"ml", "ocaml"}, {"mli", "ocaml"}, {"jl", "julia"}, {"m", "matlab"},
    {"pas", "pascal"}, {"adb", "ada"}, {"ads", "ada"}, {"cob", "cobol"},
    {"cbl", "cobol"}, {"v", "verilog"}, {"vhd", "vhdl"}, {"scm", "scheme"},
    {"rkt", "scheme"}, {"cl", "lisp"}, {"rst", "restructuredtext"},
    {"tex", "latex"}, {"sty", "latex"}, {"pgsql", "postgresql"},
    {"tf", "terraform"}, {"tfvars", "terraform"}, {"sol", "solidity"},
    {"wat", "wasm"}, {"vert", "glsl"}, {"frag", "glsl"}, {"cu", "cuda"},
    {"cuh", "cuda"}, {"coffee", "coffeescript"}, {"cr", "crystal"},
    {"vlang", "v"}, {"gql", "graphql"}, {"proto", "protobuf"},
    {"protocol buffers", "protobuf"}, {"webassembly", "wasm"},
    {"plain text", "plaintext"},
};

// Definition name -> Lexilla lexer: the 77 languages of the spec's 3.6 table.
// The other 19 definitions keep their JSON rules (SB3's JsonRuleLexer).
const NamePair kLexers[] = {
    {"c", "cpp"}, {"cpp", "cpp"}, {"csharp", "cpp"}, {"java", "cpp"},
    {"javascript", "cpp"}, {"typescript", "cpp"}, {"go", "cpp"}, {"swift", "cpp"},
    {"kotlin", "cpp"}, {"scala", "cpp"}, {"objectivec", "cpp"}, {"objectivecpp", "cpp"},
    {"cuda", "cpp"}, {"glsl", "cpp"}, {"groovy", "cpp"}, {"solidity", "cpp"},
    {"protobuf", "cpp"}, {"wgsl", "cpp"}, {"v", "cpp"},
    {"html", "hypertext"}, {"php", "hypertext"}, {"vue", "hypertext"}, {"svelte", "hypertext"},
    {"xml", "xml"}, {"json", "json"}, {"yaml", "yaml"}, {"toml", "toml"},
    {"markdown", "markdown"}, {"latex", "latex"}, {"diff", "diff"},
    {"css", "css"}, {"less", "css"}, {"scss", "css"},
    {"ini", "props"}, {"dotenv", "props"}, {"editorconfig", "props"}, {"systemd", "props"},
    {"apache", "conf"}, {"python", "python"}, {"starlark", "python"},
    {"lisp", "lisp"}, {"clojure", "lisp"}, {"scheme", "lisp"},
    {"sql", "sql"}, {"postgresql", "sql"}, {"mysql", "mysql"},
    {"ada", "ada"}, {"assembly", "asm"}, {"bash", "bash"}, {"batch", "batch"},
    {"ocaml", "caml"}, {"cmake", "cmake"}, {"cobol", "COBOL"},
    {"coffeescript", "coffeescript"}, {"d", "d"}, {"dart", "dart"}, {"erlang", "erlang"},
    {"fortran", "fortran"}, {"fsharp", "fsharp"}, {"haskell", "haskell"},
    {"julia", "julia"}, {"lua", "lua"}, {"makefile", "makefile"}, {"matlab", "matlab"},
    {"nim", "nim"}, {"nix", "nix"}, {"pascal", "pascal"}, {"perl", "perl"},
    {"powershell", "powershell"}, {"r", "r"}, {"ruby", "ruby"}, {"rust", "rust"},
    {"tcl", "tcl"}, {"visualbasic", "vb"}, {"verilog", "verilog"}, {"vhdl", "vhdl"},
    {"zig", "zig"},
};

QString lookup(const NamePair *table, size_t count, const QString &key)
{
    for (size_t i = 0; i < count; ++i) {
        if (key == QLatin1String(table[i].from))
            return QString::fromLatin1(table[i].to);
    }
    return QString();
}

bool definitionExists(const QString &name)
{
    return !name.isEmpty() && QFile::exists(QStringLiteral(":/syntax/") + name + QStringLiteral(".json"));
}

void setProperty(ScintillaEditBase *view, const char *key, const char *value)
{
    view->send(SCI_SETPROPERTY, reinterpret_cast<uptr_t>(key), reinterpret_cast<sptr_t>(value));
}

// What the catalog reads from a definition, once per definition: it never
// changes while the app runs.
struct Definition {
    TextTransforms::CommentSyntax comments;
    QStringList keywords;         // "keywords"
    QStringList typesAndBuiltins; // "types" + "builtins"
    bool caseInsensitive = false;
};

QStringList strings(const QJsonObject &obj, const char *key)
{
    QStringList list;
    for (const QJsonValue &v : obj.value(QLatin1String(key)).toArray())
        list << v.toString();
    return list;
}

const Definition &definition(const QString &name)
{
    static QHash<QString, Definition> cache;
    auto it = cache.constFind(name);
    if (it != cache.constEnd())
        return *it;
    Definition def;
    QFile file(QStringLiteral(":/syntax/") + name + QStringLiteral(".json"));
    if (!name.isEmpty() && file.open(QIODevice::ReadOnly)) {
        const QJsonObject obj = QJsonDocument::fromJson(file.readAll()).object();
        def.comments = {obj.value(QStringLiteral("singleLineComment")).toString(),
                        obj.value(QStringLiteral("multiLineCommentStart")).toString(),
                        obj.value(QStringLiteral("multiLineCommentEnd")).toString()};
        def.keywords = strings(obj, "keywords");
        def.typesAndBuiltins = strings(obj, "types") + strings(obj, "builtins");
        def.caseInsensitive = obj.value(QStringLiteral("caseInsensitiveKeywords")).toBool(false);
    }
    return *cache.insert(name, def);
}

// Lexilla lexers that lowercase a word before looking it up, so their lists
// must be lowercase whatever case the definition spells them in.
bool comparesLowercase(const QString &lexer)
{
    static const QStringList lexers = {"sql", "mysql", "conf", "COBOL", "batch", "vb", "pascal", "fortran",
                                       "ada", "vhdl", "powershell", "asm", "cmake", "hypertext"};
    return lexers.contains(lexer);
}

void setKeywordSet(ScintillaEditBase *view, int set, QStringList words, bool lowercase)
{
    if (lowercase) {
        for (QString &w : words)
            w = w.toLower();
    }
    const QByteArray list = words.join(QLatin1Char(' ')).toUtf8();
    view->send(SCI_SETKEYWORDS, set, reinterpret_cast<sptr_t>(list.constData()));
}

int keywordSetCount(ScintillaEditBase *view)
{
    const sptr_t length = view->send(SCI_DESCRIBEKEYWORDSETS);
    if (length <= 0)
        return 0;
    QByteArray sets(int(length), '\0');
    view->send(SCI_DESCRIBEKEYWORDSETS, 0, reinterpret_cast<sptr_t>(sets.data()));
    return int(sets.count('\n')) + 1;
}

// Spec 3.6: set 0 <- keywords, set 1 <- types + builtins when the lexer has a
// second set. The HTML lexer's sets are per embedded language (0 HTML,
// 1 JavaScript, 4 PHP), so its languages are placed by what their
// definitions hold: tags in set 0, script keywords in the script's set.
void setKeywords(ScintillaEditBase *view, const QString &def, const QString &lexer)
{
    const Definition &d = definition(def);
    const bool lower = d.caseInsensitive || comparesLowercase(lexer);
    if (lexer == QLatin1String("hypertext")) {
        setKeywordSet(view, 0, definition(QStringLiteral("html")).keywords, true);
        if (def == QLatin1String("php"))
            setKeywordSet(view, 4, d.keywords + d.typesAndBuiltins, true);
        else if (def != QLatin1String("html"))
            setKeywordSet(view, 1, d.keywords + d.typesAndBuiltins, false);
        return;
    }
    setKeywordSet(view, 0, d.keywords, lower);
    if (keywordSetCount(view) > 1)
        setKeywordSet(view, 1, d.typesAndBuiltins, lower);
}

// The lexer for a Small document: Lexilla's, the JSON rules for the 19
// definitions Lexilla has no lexer for, or Lexilla's null lexer for plain
// text (no styling, as Notepad++ does for normal text).
Scintilla::ILexer5 *createLexer(const QString &def, const QString &lexer)
{
    if (!lexer.isEmpty())
        return CreateLexer(lexer.toLatin1().constData());
    if (!def.isEmpty())
        return JsonRuleLexer::create(def);
    return CreateLexer("null");
}

} // namespace

namespace LexerCatalog {

QString definitionName(const QString &language)
{
    const QString lang = language.trimmed().toLower();
    if (definitionExists(lang))
        return lang;
    const QString alias = lookup(kAliases, std::size(kAliases), lang);
    return definitionExists(alias) ? alias : QString();
}

QString lexerName(const QString &language)
{
    return lookup(kLexers, std::size(kLexers), definitionName(language));
}

TextTransforms::CommentSyntax commentSyntax(const QString &language)
{
    const QString name = definitionName(language);
    return name.isEmpty() ? TextTransforms::CommentSyntax{} : definition(name).comments;
}

void apply(ScintillaEditBase *view, const QString &language, Document::FileMode mode)
{
    const QString def = definitionName(language);
    const QString name = lexerName(language);
    Scintilla::ILexer5 *lexer = mode == Document::SmallFile ? createLexer(def, name) : nullptr;
    view->send(SCI_SETILEXER, 0, reinterpret_cast<sptr_t>(lexer));
    if (lexer) {
        setProperty(view, "fold", "1");
        // Notepad++'s setting. It does not keep every trailing blank line out
        // of a fold: folding main() still hides a final empty line. SB3 keeps
        // it, for parity with Notepad++.
        setProperty(view, "fold.compact", "0");
        if (def == QLatin1String("less"))
            setProperty(view, "lexer.css.less.language", "1");
        else if (def == QLatin1String("scss"))
            setProperty(view, "lexer.css.scss.language", "1");
        else if (def == QLatin1String("markdown"))  // the whole header line, as before
            setProperty(view, "lexer.markdown.header.eolfill", "1");
        if (!name.isEmpty())
            setKeywords(view, def, name);
    }
    // A new lexer has new style ids: colour them from the current theme.
    ThemeStyleMap::apply(view, ThemeManager::instance().currentTheme(), Settings::instance().font());
}

} // namespace LexerCatalog
