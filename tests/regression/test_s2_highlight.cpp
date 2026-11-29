// S2 highlight suite (spec 2026-11-28-scintilla-migration.md, sections 3.6,
// 4.4, 5.5 and 12): the lexer catalog, the JSON-rule lexer and the theme
// style map. Scintilla state is read through ScintillaEditBase::send, found
// with qobject_cast, so the suite compiles, and fails, without SB3's code.
#include "support.h"

#include "core/document.h"
#include "syntax/jsonrulelexer.h"
#include "syntax/languagemanager.h"
#include "syntax/lexercatalog.h"
#include "ui/editor.h"
#include "ui/editorids.h"
#include "ui/theme.h"
#include "utils/settings.h"

#include <ScintillaEdit.h>

#include <QDir>
#include <QFont>

#include <algorithm>
#include <cmath>

using namespace EditorIds;

namespace {

ScintillaEditBase *sci(Editor *e) { return qobject_cast<ScintillaEditBase *>(static_cast<QObject *>(e)); }

sptr_t msg(Editor *e, unsigned int m, uptr_t w = 0, sptr_t l = 0)
{
    ScintillaEditBase *s = sci(e);
    return s ? s->send(m, w, l) : -1;
}

sptr_t bgr(const QColor &c) { return sptr_t(c.red() | (c.green() << 8) | (c.blue() << 16)); }

// The 19 definitions the spec's 3.6 table keeps on their JSON rules.
const QStringList kJsonRuleLanguages = {
    "awk", "crystal", "csv", "dockerfile", "elixir", "fish", "git", "graphql", "hcl", "jsonnet",
    "meson", "nginx", "pkl", "prolog", "restructuredtext", "sass", "terraform", "vim", "wasm"};

// A shown editor on a clean document in the given language, fully styled.
struct Fixture {
    Document doc;
    Editor *editor = nullptr;
    explicit Fixture(const QString &text, const QString &language = QString())
    {
        doc.setText(text);
        if (!language.isEmpty()) doc.setLanguage(language);
        doc.setModified(false);
        editor = new Editor(&doc);
        editor->resize(800, 600);
        editor->show();
        colourise();
    }
    ~Fixture() { delete editor; }
    void colourise() { msg(editor, SCI_COLOURISE, 0, -1); }
    QByteArray lexerName() const
    {
        const sptr_t len = msg(editor, SCI_GETLEXERLANGUAGE);
        if (len <= 0) return QByteArray();
        QByteArray name(int(len), '\0');
        msg(editor, SCI_GETLEXERLANGUAGE, 0, reinterpret_cast<sptr_t>(name.data()));
        return name;
    }
    int styleAt(int pos) const { return int(msg(editor, SCI_GETSTYLEAT, pos)); }
    sptr_t foreAt(int pos) const { return msg(editor, SCI_STYLEGETFORE, styleAt(pos)); }
};

// Byte offset of a token in an ASCII sample.
int at(const QString &text, const QString &token) { return int(text.indexOf(token)); }

// WCAG 2.x relative luminance and contrast ratio.
double luminance(const QColor &c)
{
    auto lin = [](double v) { return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
    return 0.2126 * lin(c.redF()) + 0.7152 * lin(c.greenF()) + 0.0722 * lin(c.blueF());
}

double contrast(const QColor &a, const QColor &b)
{
    const double la = luminance(a), lb = luminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

// Notepad++ last, after a theme that forces the selected text colour, so a
// case walking the list also proves the forced colour is cleared on a switch.
QVector<Theme> builtInThemes()
{
    return {Theme::defaultLight(), Theme::defaultDark(), Theme::olive(),
            Theme::solarizedLight(), Theme::solarizedDark(), Theme::monokai(),
            Theme::dracula(), Theme::nord(), Theme::notepadpp()};
}

} // namespace

class TestS2Highlight : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void everyLanguageResolvesToALexer();
    void everyDefinitionGetsItsCatalogLexer();
    void representativeLanguagesUseThemeColours_data();
    void representativeLanguagesUseThemeColours();
    void themeSwitchRestyles();
    void jsonRulesCarryBlockCommentAcrossLines();
    void jsonRulesIndentFoldingForPythonFamily();
    void jsonRulesIndentEditRefoldsLineAbove();
    void jsonRulesBraceFolding();
    void caretLineFollowsSetting();
    void currentLineNumberIsMarked();
    void arabicFallbackFontsRegistered();
    void colourEmojiFallbackRegisteredLast();
    void secondarySelectionUsesThemeColour();
    void selectionTextFollowsThemeRule();
    void notepadppSelectionMatchesNotepadpp();
};

void TestS2Highlight::initTestCase()
{
    ThemeManager::instance().applyTheme(QStringLiteral("Default Light"));
    Settings::instance().setHighlightCurrentLine(true);
}

// 5.5: every LanguageManager language resolves to one catalog entry with a lexer.
void TestS2Highlight::everyLanguageResolvesToALexer()
{
    const QStringList languages = LanguageManager::instance().availableLanguages();
    QVERIFY(!languages.isEmpty());
    for (const QString &language : languages) {
        Fixture f(QStringLiteral("x\n"), language);
        QVERIFY2(!f.lexerName().isEmpty(), qPrintable(language));
    }
}

// 3.6 table: the 96 definitions, 77 on Lexilla lexers and 19 on JSON rules.
void TestS2Highlight::everyDefinitionGetsItsCatalogLexer()
{
    const QStringList files = QDir(QStringLiteral(":/syntax")).entryList({QStringLiteral("*.json")});
    QCOMPARE(files.size(), 96);
    int lexilla = 0;
    int jsonRules = 0;
    for (const QString &file : files) {
        const QString name = file.chopped(5);
        Fixture f(QStringLiteral("x\n"), name);
        const QByteArray lexer = f.lexerName();
        if (kJsonRuleLanguages.contains(name)) {
            QVERIFY2(lexer == JsonRuleLexer::kName, qPrintable(name + ": " + lexer));
            ++jsonRules;
        } else {
            // Case-insensitive: Lexilla creates the D lexer as "d" and it
            // reports itself as "D".
            QVERIFY2(!lexer.isEmpty() && lexer.toLower() == LexerCatalog::lexerName(name).toLatin1().toLower(),
                     qPrintable(name + ": " + lexer));
            ++lexilla;
        }
    }
    QCOMPARE(lexilla, 77);
    QCOMPARE(jsonRules, 19);
}

void TestS2Highlight::representativeLanguagesUseThemeColours_data()
{
    QTest::addColumn<QString>("language");
    QTest::addColumn<QString>("text");
    QTest::addColumn<QString>("keyword");
    QTest::addColumn<QString>("comment");  // empty: the language has no comments
    QTest::addColumn<QString>("string");
    // The html and css rows check the keyword *class* colour only: Lexilla
    // styles a tag and a CSS group rule whatever the keyword lists hold (known
    // and unknown tags share a class here), so they do not test keyword sets.
    // The other rows' keywords are styled only because the list holds them.
    QTest::newRow("cpp") << "cpp" << "int main() {\n    // note here\n    return \"text\";\n}\n"
                         << "return" << "// note" << "\"text\"";
    QTest::newRow("python") << "python" << "def f():\n    # note here\n    return 'text'\n"
                            << "def" << "# note" << "'text'";
    QTest::newRow("html") << "html" << "<div class=\"text\">\n<!-- note here -->\n</div>\n"
                          << "div" << "<!-- note" << "\"text\"";
    QTest::newRow("json") << "json" << "{\n  \"key\": \"text\",\n  \"flag\": true\n}\n"
                          << "true" << "" << "\"text\"";
    QTest::newRow("yaml") << "yaml" << "key: true\n# note here\nblock: |\n  text here\n"
                          << "true" << "# note" << "text here";
    QTest::newRow("bash") << "bash" << "if true; then\n  # note here\n  echo \"text\"\nfi\n"
                          << "if" << "# note" << "\"text\"";
    QTest::newRow("sql") << "sql" << "SELECT name FROM t; -- note here\nWHERE x = 'text'\n"
                         << "SELECT" << "-- note" << "'text'";
    QTest::newRow("markdown") << "markdown" << "# Title here\n\nSome `code` here\n"
                              << "Title" << "" << "code";
    QTest::newRow("css") << "css" << "@media screen {\n  /* note here */\n  a { content: \"text\"; }\n}\n"
                         << "media" << "/* note" << "\"text\"";
    QTest::newRow("elixir") << "elixir" << "defmodule M do\n  # note here\n  def f, do: \"text\"\nend\n"
                            << "defmodule" << "# note" << "\"text\"";
}

// 5.5: a keyword, a comment and a string get the theme's colours (keyword
// bold, comment italic, as the old highlighter drew them).
void TestS2Highlight::representativeLanguagesUseThemeColours()
{
    QFETCH(QString, language);
    QFETCH(QString, text);
    QFETCH(QString, keyword);
    QFETCH(QString, comment);
    QFETCH(QString, string);
    const Theme theme = ThemeManager::instance().currentTheme();
    Fixture f(text, language);
    const int kw = at(text, keyword);
    QCOMPARE(f.foreAt(kw), bgr(theme.keyword));
    // HTML's "keyword" is a tag: the keyword colour without the bold weight
    // (the old m_tagFormat).
    if (language != QLatin1String("html"))
        QVERIFY(msg(f.editor, SCI_STYLEGETBOLD, f.styleAt(kw)));
    if (!comment.isEmpty()) {
        const int c = at(text, comment) + 1;
        QCOMPARE(f.foreAt(c), bgr(theme.comment));
        QVERIFY(msg(f.editor, SCI_STYLEGETITALIC, f.styleAt(c)));
    }
    QCOMPARE(f.foreAt(at(text, string) + 1), bgr(theme.string));
}

// 5.5: a theme switch re-styles open editors.
void TestS2Highlight::themeSwitchRestyles()
{
    const QString text = QStringLiteral("int main() { return 0; }\n");
    Fixture f(text, QStringLiteral("cpp"));
    const Theme light = ThemeManager::instance().theme(QStringLiteral("Default Light"));
    const Theme dark = ThemeManager::instance().theme(QStringLiteral("Default Dark"));
    QCOMPARE(f.foreAt(at(text, "return")), bgr(light.keyword));
    ThemeManager::instance().applyTheme(QStringLiteral("Default Dark"));
    QCOMPARE(f.foreAt(at(text, "return")), bgr(dark.keyword));
    QCOMPARE(msg(f.editor, SCI_STYLEGETBACK, STYLE_DEFAULT), bgr(dark.background));
    QCOMPARE(msg(f.editor, SCI_STYLEGETBACK, f.styleAt(0)), bgr(dark.background));
    ThemeManager::instance().applyTheme(QStringLiteral("Default Light"));
    QCOMPARE(f.foreAt(at(text, "return")), bgr(light.keyword));
}

// 5.5: JSON-rule block comments keep their state across lines, and a comment
// that ends at the start of a line ends there.
void TestS2Highlight::jsonRulesCarryBlockCommentAcrossLines()
{
    const QString text = QStringLiteral("a = 1\n/* start\nmiddle line\n*/ b = \"s\"\nc = 2\n");
    Fixture f(text, QStringLiteral("terraform"));
    QCOMPARE(f.lexerName(), QByteArray(JsonRuleLexer::kName));
    QCOMPARE(f.styleAt(at(text, "start")), STYLE_JSON_COMMENT);
    QCOMPARE(f.styleAt(at(text, "middle")), STYLE_JSON_COMMENT);
    QCOMPARE(f.styleAt(at(text, "*/")), STYLE_JSON_COMMENT);
    QCOMPARE(f.styleAt(at(text, "b =")), STYLE_JSON_DEFAULT);
    QCOMPARE(f.styleAt(at(text, "\"s\"")), STYLE_JSON_STRING);
    QCOMPARE(f.styleAt(at(text, "c = 2")), STYLE_JSON_DEFAULT);
    // Opening a comment above re-styles the lines below it.
    msg(f.editor, SCI_INSERTTEXT, 0, reinterpret_cast<sptr_t>("/* "));
    f.colourise();
    QCOMPARE(f.styleAt(3 + at(text, "a = 1")), STYLE_JSON_COMMENT);
}

// 5.5: indent folding for the python family through the JSON rules.
void TestS2Highlight::jsonRulesIndentFoldingForPythonFamily()
{
    Fixture f(QStringLiteral("def f():\n    a = 1\n\n    b = 2\nc = 3\n"));
    Scintilla::ILexer5 *lexer = JsonRuleLexer::create(QStringLiteral("python"));
    QVERIFY(lexer);
    msg(f.editor, SCI_SETILEXER, 0, reinterpret_cast<sptr_t>(lexer));
    msg(f.editor, SCI_SETPROPERTY, reinterpret_cast<uptr_t>("fold"), reinterpret_cast<sptr_t>("1"));
    f.colourise();
    QVERIFY(msg(f.editor, SCI_GETFOLDLEVEL, 0) & SC_FOLDLEVELHEADERFLAG);
    QVERIFY(!(msg(f.editor, SCI_GETFOLDLEVEL, 1) & SC_FOLDLEVELHEADERFLAG));
    QCOMPARE(msg(f.editor, SCI_GETLASTCHILD, 0, -1), sptr_t(3));
    QCOMPARE(msg(f.editor, SCI_GETFOLDPARENT, 4), sptr_t(-1));
    msg(f.editor, SCI_FOLDLINE, 0, SC_FOLDACTION_CONTRACT);
    QVERIFY(!msg(f.editor, SCI_GETLINEVISIBLE, 1));
    QVERIFY(!msg(f.editor, SCI_GETLINEVISIBLE, 3));
    QVERIFY(msg(f.editor, SCI_GETLINEVISIBLE, 4));
}

// Umar G-2: indenting line N makes line N-1 a header on the paint path, where
// Scintilla restyles and refolds from the edited line, not from the top.
void TestS2Highlight::jsonRulesIndentEditRefoldsLineAbove()
{
    Fixture f(QStringLiteral("a = 1\nb = 2\nc = 3\n"));
    msg(f.editor, SCI_SETILEXER, 0, reinterpret_cast<sptr_t>(JsonRuleLexer::create(QStringLiteral("python"))));
    msg(f.editor, SCI_SETPROPERTY, reinterpret_cast<uptr_t>("fold"), reinterpret_cast<sptr_t>("1"));
    f.colourise();
    QVERIFY(!(msg(f.editor, SCI_GETFOLDLEVEL, 0) & SC_FOLDLEVELHEADERFLAG));
    const sptr_t line1 = msg(f.editor, SCI_POSITIONFROMLINE, 1);
    msg(f.editor, SCI_INSERTTEXT, line1, reinterpret_cast<sptr_t>("    "));
    f.editor->viewport()->update();
    QTRY_VERIFY(msg(f.editor, SCI_GETENDSTYLED) >= msg(f.editor, SCI_GETLENGTH));
    QVERIFY2(msg(f.editor, SCI_GETFOLDLEVEL, 0) & SC_FOLDLEVELHEADERFLAG, "line 0 did not become a fold header");
    QCOMPARE(msg(f.editor, SCI_GETLASTCHILD, 0, -1), sptr_t(1));
}

// 3.6: brace folding for the other JSON-rule languages; braces inside
// comments and strings do not count.
void TestS2Highlight::jsonRulesBraceFolding()
{
    const QString text = QStringLiteral("resource \"x\" {\n  a = \"{\"\n  # }\n}\nb = 2\n");
    Fixture f(text, QStringLiteral("terraform"));
    QVERIFY(msg(f.editor, SCI_GETFOLDLEVEL, 0) & SC_FOLDLEVELHEADERFLAG);
    QCOMPARE(msg(f.editor, SCI_GETLASTCHILD, 0, -1), sptr_t(3));
    QVERIFY(!(msg(f.editor, SCI_GETFOLDLEVEL, 4) & SC_FOLDLEVELHEADERFLAG));
}

// Section 12: the highlight-current-line toggle takes effect at once.
void TestS2Highlight::caretLineFollowsSetting()
{
    Fixture f(QStringLiteral("one\ntwo\n"), QStringLiteral("cpp"));
    const Theme theme = ThemeManager::instance().currentTheme();
    QVERIFY(msg(f.editor, SCI_GETELEMENTISSET, SC_ELEMENT_CARET_LINE_BACK));
    const sptr_t colour = msg(f.editor, SCI_GETELEMENTCOLOUR, SC_ELEMENT_CARET_LINE_BACK);
    QCOMPARE(colour & 0xFFFFFF, bgr(theme.currentLineBackground));
    Settings::instance().setHighlightCurrentLine(false);
    QVERIFY(!msg(f.editor, SCI_GETELEMENTISSET, SC_ELEMENT_CARET_LINE_BACK));
    Settings::instance().setHighlightCurrentLine(true);
    QVERIFY(msg(f.editor, SCI_GETELEMENTISSET, SC_ELEMENT_CARET_LINE_BACK));
}

// Owner's look direction: the caret line's number is marked in the gutter,
// and the mark follows the caret.
void TestS2Highlight::currentLineNumberIsMarked()
{
    Fixture f(QStringLiteral("1\n2\n3\n4\n5\n6\n"), QStringLiteral("cpp"));
    const sptr_t mask = msg(f.editor, SCI_GETMARGINMASKN, MARGIN_LINE_NUMBERS);
    QVERIFY(mask > 0);
    auto marked = [&](int line0) { return (msg(f.editor, SCI_MARKERGET, line0) & mask) != 0; };
    msg(f.editor, SCI_GOTOLINE, 3);
    QTRY_VERIFY(marked(3));
    QVERIFY(!marked(0));
    msg(f.editor, SCI_GOTOLINE, 1);
    QTRY_VERIFY(marked(1));
    QVERIFY(!marked(3));
    Settings::instance().setHighlightCurrentLine(false);
    QTRY_VERIFY(!marked(1));
    Settings::instance().setHighlightCurrentLine(true);
    QTRY_VERIFY(marked(1));
}

// 3.6: the old editor's fallback list, registered as substitutions of the
// Settings family because Scintilla hands QFont a single family name.
void TestS2Highlight::arabicFallbackFontsRegistered()
{
    Fixture f(QStringLiteral("x\n"), QStringLiteral("cpp"));
    const QString primary = Settings::instance().font().family();
    const QStringList subs = QFont::substitutes(primary);
    const QStringList expected = {"DejaVu Sans Mono", "Liberation Mono", "Courier New", "Noto Sans Arabic", "Amiri"};
    for (const QString &family : expected) {
        if (family != primary)  // a family is never its own substitute
            QVERIFY2(subs.contains(family, Qt::CaseInsensitive), qPrintable(family));
    }
    // Qt keeps substitution names lowercased.
    QVERIFY(subs.indexOf("noto sans arabic") > subs.indexOf("courier new"));
}

// 3.6 SC6: Noto Color Emoji is the last substitution, so emoji DejaVu lacks
// (for example U+1F389) render instead of a missing-glyph box.
void TestS2Highlight::colourEmojiFallbackRegisteredLast()
{
    Fixture f(QStringLiteral("x\n"), QStringLiteral("cpp"));
    const QStringList subs = QFont::substitutes(Settings::instance().font().family());
    QVERIFY(!subs.isEmpty());
    QVERIFY2(subs.last().compare(QStringLiteral("Noto Color Emoji"), Qt::CaseInsensitive) == 0,
             qPrintable(subs.join(QStringLiteral(", "))));
}

// 3.8.8 SC7 contract (e): Scintilla draws the secondary selection colour
// whenever this editor does not own PRIMARY (another application took it, or
// the selection is over the cap). It must be the theme's selection colour,
// not Scintilla's opaque grey default, on every built-in theme.
void TestS2Highlight::secondarySelectionUsesThemeColour()
{
    const QVector<Theme> themes = {Theme::defaultLight(), Theme::defaultDark(), Theme::olive(),
                                   Theme::solarizedLight(), Theme::solarizedDark(), Theme::monokai(),
                                   Theme::dracula(), Theme::nord(), Theme::notepadpp()};
    Fixture f(QStringLiteral("int x;\n"), QStringLiteral("cpp"));
    for (const Theme &theme : themes) {
        ThemeManager::instance().applyTheme(theme);
        QVERIFY2(theme.selectionBackground.isValid(), qPrintable(theme.name));
        const sptr_t expected = bgr(theme.selectionBackground) | (sptr_t(0xFF) << 24);
        const sptr_t colour = msg(f.editor, SCI_GETELEMENTCOLOUR, SC_ELEMENT_SELECTION_SECONDARY_BACK);
        QVERIFY2((colour & 0xFFFFFFFF) == expected,
                 qPrintable(QString("%1: 0x%2, expected 0x%3").arg(theme.name)
                                .arg(colour & 0xFFFFFFFF, 8, 16, QChar('0')).arg(expected, 8, 16, QChar('0'))));
    }
    ThemeManager::instance().applyTheme(QStringLiteral("Default Light"));
}

// SC7-T gate F2: 1.0.2 drew selected text in the theme's selectionForeground.
// Rule: a theme with a valid selectionForeground forces it on every selection
// kind; a theme without one (Notepad++, as in Notepad++ itself) keeps the
// syntax colours, so its selection text elements are left unset.
void TestS2Highlight::selectionTextFollowsThemeRule()
{
    const int elements[] = {SC_ELEMENT_SELECTION_TEXT, SC_ELEMENT_SELECTION_ADDITIONAL_TEXT,
                            SC_ELEMENT_SELECTION_SECONDARY_TEXT, SC_ELEMENT_SELECTION_INACTIVE_TEXT};
    Fixture f(QStringLiteral("// note\nconst char *s = \"str\";\n"), QStringLiteral("cpp"));
    for (const Theme &theme : builtInThemes()) {
        ThemeManager::instance().applyTheme(theme);
        const bool forced = theme.selectionForeground.isValid();
        const sptr_t expected = bgr(theme.selectionForeground) | (sptr_t(0xFF) << 24);
        for (int element : elements) {
            const QString where = QString("%1, element %2").arg(theme.name).arg(element);
            QVERIFY2((msg(f.editor, SCI_GETELEMENTISSET, element) != 0) == forced, qPrintable(where));
            if (forced)
                QVERIFY2((msg(f.editor, SCI_GETELEMENTCOLOUR, element) & 0xFFFFFFFF) == expected, qPrintable(where));
        }
        if (forced) {
            // Contrast sanity: a forced selected-text colour must stay readable.
            const double ratio = contrast(theme.selectionForeground, theme.selectionBackground);
            QVERIFY2(ratio >= 3.0, qPrintable(QString("%1: %2:1").arg(theme.name).arg(ratio)));
        }
    }
    ThemeManager::instance().applyTheme(QStringLiteral("Default Light"));
}

// Notepad++'s own default (PowerEditor/src/stylers.model.xml, GlobalStyles
// "Selected text colour": bgColor C0C0C0, its fgColor locked unless
// enableSelectFgColor.xml exists), so selected text keeps syntax colours.
void TestS2Highlight::notepadppSelectionMatchesNotepadpp()
{
    const Theme npp = Theme::notepadpp();
    QCOMPARE(npp.selectionBackground, QColor(QStringLiteral("#c0c0c0")));
    QVERIFY(!npp.selectionForeground.isValid());
    QVERIFY(contrast(npp.foreground, npp.selectionBackground) >= 4.5);
    // Export and re-import must not turn "keep syntax colours" into black.
    QVERIFY(!Theme::fromJson(npp.toJson()).selectionForeground.isValid());
}

PRIMEEDIT_REGRESSION_MAIN(TestS2Highlight)

#include "test_s2_highlight.moc"
