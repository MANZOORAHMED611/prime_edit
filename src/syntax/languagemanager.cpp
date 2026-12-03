#include "languagemanager.h"
#include <QFileInfo>
#include <QRegularExpression>

#include <utility>

LanguageManager &LanguageManager::instance()
{
    static LanguageManager instance;
    return instance;
}

LanguageManager::LanguageManager()
{
    initMappings();
    initConfigFileMappings();
}

// B4: build, version-control and server configuration files, and the
// definitions no file name selects. Without these, apache, cmake,
// editorconfig, git, makefile, matlab, meson, mysql and v were missing from
// the Language menu, which lists availableLanguages().
void LanguageManager::initConfigFileMappings()
{
    const std::pair<const char *, const char *> extensions[] = {
        {"cmake", "CMake"}, {"mk", "Makefile"}, {"mak", "Makefile"},
        // .v stays Verilog (as in Notepad++); .vsh is V's script extension.
        {"vsh", "V"},
        // Notepad++'s langs.xml lists C as "c lex".
        {"lex", "C"},
    };
    for (const auto &[ext, language] : extensions) {
        m_extensionToLanguage[ext] = language;
        m_languageToExtensions[language].append(ext);
    }
    const std::pair<const char *, const char *> names[] = {
        {"Makefile.am", "Makefile"}, {"Makefile.in", "Makefile"},
        {"Containerfile", "Dockerfile"}, {"meson.options", "Meson"},
        {".htaccess", "Apache"}, {"httpd.conf", "Apache"}, {"apache2.conf", "Apache"},
        // Git's definition is the rebase todo list and commit message;
        // .gitconfig is INI syntax ([section], key = value).
        {"git-rebase-todo", "Git"}, {"COMMIT_EDITMSG", "Git"}, {"MERGE_MSG", "Git"},
        {"TAG_EDITMSG", "Git"}, {".gitconfig", "INI"},
        {".vimrc", "Vim"}, {"_vimrc", "Vim"}, {".gvimrc", "Vim"}, {"_gvimrc", "Vim"},
    };
    for (const auto &[name, language] : names)
        m_filenameToLanguage[name] = language;
    m_shebangToLanguage["make"] = "Makefile";  // debian/rules: #!/usr/bin/make -f
    // .m stays Objective-C and .sql generic SQL: MATLAB and MySQL are chosen
    // from the Language menu only.
    m_menuOnlyLanguages = {QStringLiteral("MATLAB"), QStringLiteral("MySQL")};
}

namespace {

using Mapping = std::pair<const char *, const char *>;

// Extension -> language (lower case; "R" is listed as well). The build,
// version-control and server ones are in initConfigFileMappings.
const Mapping kExtensions[] = {
    // C/C++ as in Notepad++'s langs.xml: headers are C++ (.lex is above)
    {"c", "C"}, {"h", "C++"}, {"cpp", "C++"}, {"cxx", "C++"}, {"cc", "C++"}, {"hpp", "C++"},
    {"hxx", "C++"}, {"hh", "C++"},

    // Python
    {"py", "Python"}, {"pyw", "Python"}, {"pyx", "Python"}, {"pyi", "Python"},

    // JavaScript/TypeScript
    {"js", "JavaScript"}, {"mjs", "JavaScript"}, {"cjs", "JavaScript"}, {"jsx", "JavaScript"},
    {"ts", "TypeScript"}, {"tsx", "TypeScript"},

    // Web
    {"html", "HTML"}, {"htm", "HTML"}, {"xhtml", "HTML"}, {"css", "CSS"}, {"scss", "SCSS"},
    {"sass", "SASS"}, {"less", "LESS"}, {"vue", "Vue"}, {"svelte", "Svelte"},

    // Data formats
    {"json", "JSON"}, {"jsonnet", "Jsonnet"}, {"libsonnet", "Jsonnet"}, {"yaml", "YAML"},
    {"yml", "YAML"}, {"xml", "XML"}, {"toml", "TOML"}, {"ini", "INI"}, {"cfg", "INI"},
    {"conf", "INI"},

    // Markdown
    {"md", "Markdown"}, {"markdown", "Markdown"}, {"mdown", "Markdown"},

    // Shell / Scripting
    {"sh", "Bash"}, {"bash", "Bash"}, {"zsh", "Bash"}, {"fish", "Fish"}, {"ps1", "PowerShell"},
    {"psm1", "PowerShell"}, {"bat", "Batch"}, {"cmd", "Batch"}, {"awk", "Awk"},

    // Systems languages
    {"rs", "Rust"}, {"go", "Go"}, {"asm", "Assembly"}, {"s", "Assembly"},

    // JVM languages
    {"java", "Java"}, {"kt", "Kotlin"}, {"kts", "Kotlin"}, {"scala", "Scala"}, {"groovy", "Groovy"},
    {"gradle", "Groovy"},

    // .NET languages
    {"cs", "C#"}, {"fs", "F#"}, {"vb", "Visual Basic"},

    // Ruby
    {"rb", "Ruby"}, {"erb", "Ruby"}, {"rake", "Ruby"}, {"gemspec", "Ruby"},

    // PHP
    {"php", "PHP"}, {"phtml", "PHP"},

    // Perl
    {"pl", "Perl"}, {"pm", "Perl"},

    // Lua
    {"lua", "Lua"},

    // SQL
    {"sql", "SQL"},

    // LaTeX
    {"tex", "LaTeX"}, {"latex", "LaTeX"}, {"sty", "LaTeX"},

    // Functional languages
    {"hs", "Haskell"}, {"lhs", "Haskell"}, {"ml", "OCaml"}, {"mli", "OCaml"}, {"erl", "Erlang"},
    {"ex", "Elixir"}, {"exs", "Elixir"},

    // Mobile
    {"swift", "Swift"}, {"m", "Objective-C"}, {"mm", "Objective-C++"}, {"dart", "Dart"},

    // Config files
    {"dockerfile", "Dockerfile"}, {"nginx", "Nginx"}, {"csv", "CSV"},

    // Systems languages (additional)
    {"d", "D"}, {"di", "D"}, {"zig", "Zig"}, {"nim", "Nim"}, {"nims", "Nim"}, {"nimble", "Nim"},
    {"f90", "Fortran"}, {"f95", "Fortran"}, {"f03", "Fortran"}, {"f08", "Fortran"},
    {"f", "Fortran"}, {"for", "Fortran"},

    // Scientific
    {"r", "R"}, {"R", "R"}, {"rmd", "R"}, {"jl", "Julia"},

    // Legacy
    {"cob", "COBOL"}, {"cbl", "COBOL"}, {"cpy", "COBOL"}, {"pas", "Pascal"}, {"pp", "Pascal"},
    {"lpr", "Pascal"}, {"dpr", "Pascal"}, {"adb", "Ada"}, {"ads", "Ada"},

    // Hardware description
    {"vhd", "VHDL"}, {"vhdl", "VHDL"},

    // Scripting (additional)
    {"tcl", "Tcl"}, {"tk", "Tcl"},

    // Functional (additional)
    {"scm", "Scheme"}, {"ss", "Scheme"}, {"rkt", "Scheme"}, {"cl", "Lisp"}, {"lisp", "Lisp"},
    {"lsp", "Lisp"}, {"asd", "Lisp"}, {"clj", "Clojure"}, {"cljs", "Clojure"}, {"cljc", "Clojure"},
    {"edn", "Clojure"}, {"fsx", "F#"}, {"fsi", "F#"},

    // Other
    {"pro", "Prolog"}, {"vim", "Vim"}, {"vimrc", "Vim"}, {"pgsql", "PostgreSQL"},
    {"rst", "reStructuredText"}, {"rest", "reStructuredText"}, {"graphql", "GraphQL"},
    {"gql", "GraphQL"}, {"proto", "Protocol Buffers"}, {"tf", "Terraform"}, {"tfvars", "Terraform"},
    {"hcl", "HCL"}, {"sol", "Solidity"}, {"wat", "WebAssembly"}, {"wast", "WebAssembly"},
    {"vert", "GLSL"}, {"frag", "GLSL"}, {"geom", "GLSL"}, {"comp", "GLSL"}, {"glsl", "GLSL"},
    {"cu", "CUDA"}, {"cuh", "CUDA"}, {"coffee", "CoffeeScript"}, {"cr", "Crystal"},
    {"v", "Verilog"}, {"sv", "Verilog"}, {"wgsl", "WGSL"}, {"nix", "Nix"}, {"pkl", "Pkl"},
    {"diff", "Diff"}, {"patch", "Diff"}, {"env", "Dotenv"}, {"service", "Systemd"},
    {"timer", "Systemd"}, {"socket", "Systemd"}, {"mount", "Systemd"}, {"target", "Systemd"},
    {"path", "Systemd"}, {"slice", "Systemd"}, {"star", "Starlark"}, {"bzl", "Starlark"},

    // Plain text
    {"txt", "Plain Text"}, {"text", "Plain Text"}, {"log", "Plain Text"},
};

// Exact file names (any path's last component) -> language.
const Mapping kFilenames[] = {
    {"Makefile", "Makefile"}, {"makefile", "Makefile"}, {"GNUmakefile", "Makefile"},
    {"CMakeLists.txt", "CMake"}, {"Dockerfile", "Dockerfile"}, {"docker-compose.yml", "YAML"},
    {"docker-compose.yaml", "YAML"}, {".gitignore", "Git"}, {".gitattributes", "Git"},
    {".gitmodules", "Git"}, {"Gemfile", "Ruby"}, {"Rakefile", "Ruby"}, {"package.json", "JSON"},
    {"tsconfig.json", "JSON"}, {"Cargo.toml", "TOML"}, {"go.mod", "Go"}, {"go.sum", "Go"},
    {".editorconfig", "EditorConfig"}, {".env", "Dotenv"}, {".env.local", "Dotenv"},
    {".env.development", "Dotenv"}, {".env.production", "Dotenv"}, {".env.test", "Dotenv"},
    {".env.example", "Dotenv"}, {"meson.build", "Meson"}, {"meson_options.txt", "Meson"},
    {"BUILD", "Starlark"}, {"BUILD.bazel", "Starlark"}, {"WORKSPACE", "Starlark"},
    {"WORKSPACE.bazel", "Starlark"}, {"BUCK", "Starlark"}, {"flake.nix", "Nix"},
    {"default.nix", "Nix"}, {"shell.nix", "Nix"},
};

// The program a "#!" line runs (after /usr/bin/env) -> language.
const Mapping kShebangs[] = {
    {"python", "Python"}, {"python3", "Python"}, {"python2", "Python"}, {"node", "JavaScript"},
    {"nodejs", "JavaScript"}, {"bash", "Bash"}, {"sh", "Bash"}, {"zsh", "Bash"}, {"ruby", "Ruby"},
    {"perl", "Perl"}, {"php", "PHP"}, {"lua", "Lua"},
};

} // namespace

void LanguageManager::initMappings()
{
    for (const auto &[ext, language] : kExtensions)
        m_extensionToLanguage[ext] = language;
    // Reverse mapping, built from the sorted map: each language lists its
    // extensions in key order.
    for (auto it = m_extensionToLanguage.begin(); it != m_extensionToLanguage.end(); ++it) {
        m_languageToExtensions[it.value()].append(it.key());
    }
    for (const auto &[name, language] : kFilenames)
        m_filenameToLanguage[name] = language;
    for (const auto &[program, language] : kShebangs)
        m_shebangToLanguage[program] = language;
}

QString LanguageManager::languageForExtension(const QString &extension) const
{
    QString ext = extension.toLower();
    if (ext.startsWith('.')) {
        ext = ext.mid(1);
    }
    return m_extensionToLanguage.value(ext, "Plain Text");
}

// Takes a bare file name or a full path; only the last component counts, so
// "/src/Makefile" is a Makefile and a dotted directory lends no extension.
QString LanguageManager::languageForFilename(const QString &filename) const
{
    const QString name = QFileInfo(filename).fileName();
    // Check exact filename match first
    if (m_filenameToLanguage.contains(name)) {
        return m_filenameToLanguage.value(name);
    }

    // Try extension. A dot-leading name with no name match keeps its suffix,
    // as 1.1.2's extension lookup did (".vimrc" -> "vimrc" -> Vim).
    const int dotIndex = name.lastIndexOf('.');
    if (dotIndex >= 0) {
        return languageForExtension(name.mid(dotIndex + 1));
    }

    return "Plain Text";
}

QString LanguageManager::languageForFile(const QString &path, const QString &firstLine) const
{
    const QString byName = languageForFilename(path);
    if (byName != QLatin1String("Plain Text"))
        return byName;
    const QString byShebang = languageForShebang(firstLine);
    return byShebang.isEmpty() ? byName : byShebang;
}

QString LanguageManager::languageForShebang(const QString &shebang) const
{
    if (!shebang.startsWith("#!")) {
        return QString();
    }

    QString line = shebang.mid(2).trimmed();

    // Handle env
    if (line.startsWith("/usr/bin/env ")) {
        line = line.mid(13).trimmed();
    } else {
        // Get just the program name
        int spaceIndex = line.indexOf(' ');
        if (spaceIndex > 0) {
            line = line.left(spaceIndex);
        }
        int slashIndex = line.lastIndexOf('/');
        if (slashIndex >= 0) {
            line = line.mid(slashIndex + 1);
        }
    }

    // Get first word (program name)
    int spaceIndex = line.indexOf(' ');
    if (spaceIndex > 0) {
        line = line.left(spaceIndex);
    }

    return m_shebangToLanguage.value(line, QString());
}

QStringList LanguageManager::availableLanguages() const
{
    QStringList languages = m_languageToExtensions.keys();
    for (const QString &language : m_filenameToLanguage)
        languages << language;
    languages << m_menuOnlyLanguages;
    languages.removeDuplicates();
    languages.sort();
    return languages;
}

QStringList LanguageManager::extensionsForLanguage(const QString &language) const
{
    return m_languageToExtensions.value(language);
}

QString LanguageManager::detectLanguage(const QString &filename, const QString &content) const
{
    // File name, extension, then shebang: what a file gets on open
    const QString lang = languageForFile(filename, content.section('\n', 0, 0));
    if (lang != "Plain Text") {
        return lang;
    }

    if (!content.isEmpty()) {
        // Content heuristics
        if (content.contains("<!DOCTYPE html>") || content.contains("<html")) {
            return "HTML";
        }
        if (content.contains("<?php")) {
            return "PHP";
        }
        if (content.startsWith("{") && content.contains(":")) {
            return "JSON";
        }
    }

    return "Plain Text";
}

QString LanguageManager::resolveLanguageName(const QString &name) const
{
    if (name.isEmpty())
        return QString();
    if (name.compare(QLatin1String("normal"), Qt::CaseInsensitive) == 0)
        return QStringLiteral("Plain Text");
    for (const QString &language : availableLanguages()) {
        if (language.compare(name, Qt::CaseInsensitive) == 0)
            return language;
    }
    return m_extensionToLanguage.value(name.toLower());
}

QString LanguageManager::definitionPath(const QString &language) const
{
    return ":/syntax/" + language.toLower() + ".json";
}
