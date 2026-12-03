// D4b characterization: the language mapping tables (LanguageManager) and the
// nine built-in themes (Theme), as master produced them before the D4 refactor
// turned initMappings into a data table and moved the presets to their own file,
// and what LargeFileReader::open reports for each byte-order mark.
#include "test_d4b.h"

#include "core/largefile.h"
#include "syntax/languagemanager.h"
#include "ui/theme.h"

#include <QJsonDocument>
#include <QJsonObject>

#include <functional>
#include <utility>

namespace {

// Every special file name the tables held on master, plus names that must
// fall through to the extension or to Plain Text.
const char *const kFilenames[] = {
    "apache2.conf", "BUCK", "BUILD", "BUILD.bazel", "Cargo.toml", "CMakeLists.txt",
    "COMMIT_EDITMSG", "Containerfile", "default.nix", "docker-compose.yaml",
    "docker-compose.yml", "Dockerfile", ".editorconfig", ".env", ".env.development",
    ".env.example", ".env.local", ".env.production", ".env.test", "flake.nix", "Gemfile",
    ".gitattributes", ".gitconfig", ".gitignore", ".gitmodules", "git-rebase-todo",
    "GNUmakefile", "go.mod", "go.sum", ".gvimrc", "_gvimrc", ".htaccess", "httpd.conf",
    "makefile", "Makefile", "Makefile.am", "Makefile.in", "MERGE_MSG", "meson.build",
    "meson.options", "meson_options.txt", "package.json", "Rakefile", "shell.nix",
    "TAG_EDITMSG", "tsconfig.json", ".vimrc", "_vimrc", "WORKSPACE", "WORKSPACE.bazel",
    // Fall-through probes
    "/src/dir.d/Makefile", "README", "notes.TXT", "x.R", "archive.tar.gz", ".bashrc",
    "dockerfile", "cmakelists.txt", "a.unknownext", "noext.",
};

// Every interpreter the shebang table held on master, plus misses.
const char *const kInterpreters[] = {
    "bash", "lua", "make", "node", "nodejs", "perl", "php", "python", "python2",
    "python3", "ruby", "sh", "zsh", "env", "tclsh", "pwsh",
};

QString languageDump()
{
    const LanguageManager &lm = LanguageManager::instance();
    QStringList out;
    QStringList extensions;
    for (const QString &language : lm.availableLanguages()) {
        const QStringList exts = lm.extensionsForLanguage(language);
        out << QStringLiteral("language\t%1\t%2").arg(language, exts.join(QLatin1Char(',')));
        extensions << exts;
    }
    extensions.removeDuplicates();
    extensions.sort();
    for (const QString &ext : extensions) {
        out << QStringLiteral("extension\t%1\t%2").arg(ext, lm.languageForExtension(ext));
        out << QStringLiteral("extension\t.%1\t%2").arg(ext.toUpper(), lm.languageForExtension("." + ext.toUpper()));
    }
    for (const char *name : kFilenames)
        out << QStringLiteral("filename\t%1\t%2").arg(QLatin1String(name), lm.languageForFilename(QLatin1String(name)));
    for (const char *program : kInterpreters) {
        const QString p = QLatin1String(program);
        out << QStringLiteral("shebang\t%1\t%2|%3|%4")
                   .arg(p, lm.languageForShebang("#!/usr/bin/env " + p),
                        lm.languageForShebang("#!/usr/bin/" + p + " -f"), lm.languageForShebang(p));
    }
    return out.join(QLatin1Char('\n')) + QLatin1Char('\n');
}

const std::pair<const char *, std::function<Theme()>> kPresets[] = {
    {"defaultDark", Theme::defaultDark},       {"defaultLight", Theme::defaultLight},
    {"olive", Theme::olive},                   {"monokai", Theme::monokai},
    {"dracula", Theme::dracula},               {"nord", Theme::nord},
    {"solarizedDark", Theme::solarizedDark},   {"solarizedLight", Theme::solarizedLight},
    {"notepadpp", Theme::notepadpp},
};

QString jsonText(const QJsonObject &obj)
{
    return QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Indented));
}

} // namespace

class TestD4bTables : public QObject
{
    Q_OBJECT

private slots:
    void languageMappingMatchesSnapshot()
    {
        D4B_COMPARE_SNAPSHOT(languageDump(), QStringLiteral("languages.txt"));
    }

    void builtInThemesMatchSnapshot()
    {
        QString dump;
        for (const auto &[function, make] : kPresets) {
            const Theme theme = make();
            dump += QStringLiteral("== %1\n").arg(QLatin1String(function)) + jsonText(theme.toJson());
            dump += QStringLiteral("selectionForeground valid: %1\n").arg(theme.selectionForeground.isValid());
            dump += theme.toStyleSheet();
        }
        // What fromJson makes of missing and unparsable values.
        dump += QStringLiteral("== fromJson({})\n") + jsonText(Theme::fromJson(QJsonObject()).toJson());
        const QJsonObject odd{{"name", 7}, {"isDark", "yes"}, {"background", "red"},
                              {"foreground", "#abc"}, {"keyword", "nonsense"}, {"operator", "#80ff0000"}};
        dump += QStringLiteral("== fromJson(odd)\n") + jsonText(Theme::fromJson(odd).toJson());
        D4B_COMPARE_SNAPSHOT(dump, QStringLiteral("themes.txt"));
    }

    void builtInThemesRoundTripThroughJson()
    {
        for (const auto &[function, make] : kPresets) {
            const Theme theme = make();
            const Theme back = Theme::fromJson(theme.toJson());
            QVERIFY2(back.toJson() == theme.toJson(), function);
            QCOMPARE(back.name, theme.name);
            QCOMPARE(back.author, theme.author);
            QCOMPARE(back.isDark, theme.isDark);
            QCOMPARE(back.selectionForeground.isValid(), theme.selectionForeground.isValid());
            QCOMPARE(back.toStyleSheet(), theme.toStyleSheet());
        }
    }

    void largeFileOpenReportsEncodingFromBom()
    {
        regression::TempDir dir;
        const QPair<const char *, QByteArray> files[] = {
            {"utf8bom", QByteArray("\xEF\xBB\xBFline one\nline two\n")},
            {"utf16le", QByteArray("\xFF\xFEl\0i\0\n\0", 8)},
            {"utf16be", QByteArray("\xFE\xFF\0l\0i\0\n", 8)},
            {"plain", QByteArray("plain\ntext\n")},
            {"short", QByteArray("\xEF\xBB")},
            {"empty", QByteArray()},
        };
        QStringList out;
        for (const auto &[name, bytes] : files) {
            const QString path = dir.filePath(QLatin1String(name));
            QVERIFY(regression::writeBytes(path, bytes));
            LargeFileReader reader;
            const bool opened = reader.open(path);
            const bool indexed = opened && reader.waitForIndex();
            out << QStringLiteral("%1 open=%2 open?=%3 size=%4 encoding=%5 indexed=%6 lines=%7 first=[%8]")
                       .arg(QLatin1String(name)).arg(opened).arg(reader.isOpen()).arg(reader.fileSize())
                       .arg(reader.encoding()).arg(indexed).arg(reader.lineCount())
                       .arg(opened ? reader.line(0).toUtf8().toHex() : QByteArray());
        }
        LargeFileReader missing;
        out << QStringLiteral("missing open=%1 open?=%2").arg(missing.open(dir.filePath("nope"))).arg(missing.isOpen());
        D4B_COMPARE_SNAPSHOT(out.join(QLatin1Char('\n')) + QLatin1Char('\n'), QStringLiteral("largefile_open.txt"));
    }
};

PRIMEEDIT_REGRESSION_MAIN(TestD4bTables)
#include "test_d4b_tables.moc"
