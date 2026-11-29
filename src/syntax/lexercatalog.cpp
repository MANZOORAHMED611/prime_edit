#include "syntax/lexercatalog.h"

#include <ILexer.h>
#include <Lexilla.h>
#include <ScintillaEditBase.h>

#include <QFile>
#include <QHash>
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

// Read once per definition: the delimiters never change while the app runs.
TextTransforms::CommentSyntax commentSyntax(const QString &language)
{
    static QHash<QString, TextTransforms::CommentSyntax> cache;
    const QString name = definitionName(language);
    if (name.isEmpty())
        return {};
    auto it = cache.constFind(name);
    if (it != cache.constEnd())
        return *it;
    QFile file(QStringLiteral(":/syntax/") + name + QStringLiteral(".json"));
    TextTransforms::CommentSyntax syntax;
    if (file.open(QIODevice::ReadOnly)) {
        const QJsonObject obj = QJsonDocument::fromJson(file.readAll()).object();
        syntax = {obj.value(QStringLiteral("singleLineComment")).toString(),
                  obj.value(QStringLiteral("multiLineCommentStart")).toString(),
                  obj.value(QStringLiteral("multiLineCommentEnd")).toString()};
    }
    cache.insert(name, syntax);
    return syntax;
}

void apply(ScintillaEditBase *view, const QString &language, Document::FileMode mode)
{
    const QString name = mode == Document::SmallFile ? lexerName(language) : QString();
    if (name.isEmpty()) {
        view->send(SCI_SETILEXER, 0, 0);
        return;
    }
    Scintilla::ILexer5 *lexer = CreateLexer(name.toLatin1().constData());
    view->send(SCI_SETILEXER, 0, reinterpret_cast<sptr_t>(lexer));
    setProperty(view, "fold", "1");
    // Notepad++'s setting. It does not keep every trailing blank line out of
    // a fold: folding main() still hides a final empty line. Whether to change
    // that is SB3's call.
    setProperty(view, "fold.compact", "0");
    const QString def = definitionName(language);
    if (def == QLatin1String("less"))
        setProperty(view, "lexer.css.less.language", "1");
    else if (def == QLatin1String("scss"))
        setProperty(view, "lexer.css.scss.language", "1");
}

} // namespace LexerCatalog
