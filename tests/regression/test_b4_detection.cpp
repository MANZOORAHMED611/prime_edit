// B4: charset and language detection (QA on 1.1.1).
//  1. Short Western Latin-1 text was detected as Shift_JIS, decoded lossily
//     and opened read-only as mojibake, although ISO-8859-1/windows-1252
//     decode every byte. Real CJK, Cyrillic, Arabic and Greek samples must
//     still detect, or at least decode losslessly.
//  2. A short file with NULs at odd offsets ("a\0b\0c\n") was taken for
//     BOM-less UTF-16LE and shown as "ab" U+0A63; an edit was saved as UTF-16.
//  3. Makefile, CMakeLists.txt, .gitignore, Dockerfile and shebang scripts
//     opened as Plain Text (open used the extension only), and nine syntax
//     definitions were unreachable from any file name or the Language menu.
//  Also: Lexilla's Tcl folder shifted a negative fold level left (UBSan).
#include "support.h"

#include "core/charsetdetector.h"
#include "core/document.h"
#include "core/textcodec.h"
#include "syntax/languagemanager.h"
#include "syntax/lexercatalog.h"
#include "ui/editor.h"
#include "ui/mainwindow.h"

#include <ScintillaEdit.h>

#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMenu>
#include <QMenuBar>

namespace {

QString latin1(const QByteArray &bytes) { return QString::fromLatin1(bytes); }

// Every action label under the Language menu's letter submenus.
QStringList languageMenuEntries(MainWindow &mw)
{
    QStringList entries;
    for (QAction *top : mw.menuBar()->actions()) {
        if (top->text().remove(QLatin1Char('&')) != QStringLiteral("Language") || !top->menu())
            continue;
        for (QAction *a : top->menu()->actions()) {
            if (!a->menu())
                continue;
            for (QAction *item : a->menu()->actions())
                entries << item->text();
        }
    }
    return entries;
}

// The display name ("name") of every resources/syntax definition, by file.
QMap<QString, QString> syntaxDefinitions()
{
    QMap<QString, QString> defs;
    const QDir dir(QStringLiteral(":/syntax"));
    for (const QString &file : dir.entryList({QStringLiteral("*.json")})) {
        QFile f(dir.filePath(file));
        if (!f.open(QIODevice::ReadOnly))
            continue;
        defs.insert(file.chopped(5), QJsonDocument::fromJson(f.readAll()).object().value("name").toString());
    }
    return defs;
}

QByteArray lexerOf(Editor *editor)
{
    auto *sci = qobject_cast<ScintillaEditBase *>(static_cast<QObject *>(editor));
    const sptr_t len = sci->send(SCI_GETLEXERLANGUAGE);
    if (len <= 0)
        return QByteArray();
    QByteArray name(int(len), '\0');
    sci->send(SCI_GETLEXERLANGUAGE, 0, reinterpret_cast<sptr_t>(name.data()));
    return name;
}

} // namespace

class TestB4Detection : public QObject
{
    Q_OBJECT

private slots:
    // Bug 1
    void westernTextIsNotShiftJis_data();
    void westernTextIsNotShiftJis();
    void corpusDetectsOrDecodesLosslessly_data();
    void corpusDetectsOrDecodesLosslessly();
    void noLossyPickWhenLosslessExists_data();
    void noLossyPickWhenLosslessExists();
    void unassignedWindows1252BytesAreNotWindows1252();
    // Bug 2
    void oddNulsInShortFileAreNotUtf16();
    void plausibleBomlessUtf16StillDetected();
    // Bug 3
    void openDetectsLanguageByNameExtensionShebang_data();
    void openDetectsLanguageByNameExtensionShebang();
    void everyDefinitionResolvesAndIsInLanguageMenu();
    // Lexilla Tcl fold level (UBSan only reports it in a sanitizer build)
    void tclUnbalancedBracesFold();
};

void TestB4Detection::westernTextIsNotShiftJis_data()
{
    QTest::addColumn<QByteArray>("bytes");
    QTest::newRow("naive resume") << QByteArray("na\xEFve r\xE9sum\xE9\n");
    QTest::newRow("resume") << QByteArray("r\xE9sum\xE9\n");
    QTest::newRow("Sao Paulo") << QByteArray("S\xE3o Paulo, Bras\xEDlia\n");
    QTest::newRow("ete") << QByteArray("\xE9t\xE9\n");
    QTest::newRow("deja vu") << QByteArray("d\xE9j\xE0 vu\n");
    QTest::newRow("etes") << QByteArray("\xE9t\xE9s\n");
    QTest::newRow("informacao") << QByteArray("A informa\xE7\xE3o e a na\xE7\xE3o\n");
    QTest::newRow("Gruesse") << QByteArray("Gr\xFC\xDF" "e aus K\xF6ln und M\xFCnchen\n");
    QTest::newRow("Spanish") << QByteArray("\xBFQu\xE9 tal? A\xF1o nuevo, \xA1ol\xE9!\n");
    QTest::newRow("French long") << QByteArray(
        "L'\xE9t\xE9 dernier, nous sommes all\xE9s \xE0 la mer avec mes \xE9l\xE8ves.\n"
        "Le gar\xE7on a mang\xE9 une cr\xE8me br\xFBl\xE9" "e tr\xE8s sucr\xE9" "e.\n");
}

// The QA files: detected as a Western charset, editable, decoded exactly.
void TestB4Detection::westernTextIsNotShiftJis()
{
    QFETCH(QByteArray, bytes);
    const QString guess = CharsetDetector::detectCharset(bytes).name;
    QVERIFY2(guess == "ISO-8859-1" || guess == "windows-1252", qPrintable(guess));

    regression::TempDir dir;
    const QString path = dir.filePath("western.txt");
    QVERIFY(regression::writeBytes(path, bytes));
    Document doc;
    QVERIFY(doc.load(path));
    QVERIFY2(!doc.wasDecodedLossily(), qPrintable(doc.encoding()));
    QVERIFY(!doc.isReadOnly());
    QCOMPARE(doc.text(), latin1(bytes));
}

void TestB4Detection::corpusDetectsOrDecodesLosslessly_data()
{
    QTest::addColumn<QString>("text");
    QTest::addColumn<QString>("encodeAs");
    QTest::addColumn<QStringList>("accepted");
    const QString ja = QString::fromUtf8("日本語のテキストです。これはテストです。\n東京都に住んでいます。\n"
                                         "漢字とひらがなとカタカナを使います。\n");
    const QString zh = QString::fromUtf8("这是一个中文文本的例子。我们正在测试编码检测。\n北京是中国的首都。\n"
                                         "今天天气很好，我们去公园散步。\n");
    const QString tw = QString::fromUtf8("這是一個繁體中文的例子。我們正在測試編碼檢測。\n台北是台灣的城市。\n"
                                         "今天天氣很好，我們去公園散步。\n");
    const QString ko = QString::fromUtf8("안녕하세요. 이것은 한국어 텍스트입니다.\n서울은 대한민국의 수도입니다.\n"
                                         "오늘은 날씨가 좋습니다.\n");
    const QString ru = QString::fromUtf8("Привет, мир! Это тестовый текст на русском языке.\n"
                                         "Москва является столицей России.\nСегодня хорошая погода.\n");
    const QString ar = QString::fromUtf8("مرحبا بالعالم. هذا نص تجريبي باللغة العربية.\nالقاهرة عاصمة مصر.\n"
                                         "الطقس جميل اليوم.\n");
    const QString el = QString::fromUtf8("Γειά σου κόσμε. Αυτό είναι ένα δοκιμαστικό κείμενο.\n"
                                         "Η Αθήνα είναι η πρωτεύουσα της Ελλάδας.\nΣήμερα ο καιρός είναι καλός.\n");
    auto row = [](const char *name, const QString &text, const char *enc, const QStringList &accepted) {
        QTest::newRow(name) << text << QString::fromLatin1(enc) << accepted;
    };
    row("Shift_JIS", ja, "Shift_JIS", {"Shift_JIS"});
    row("EUC-JP", ja, "EUC-JP", {"EUC-JP"});
    row("GBK", zh, "GBK", {"GB18030", "GBK"});
    row("GB18030", zh, "GB18030", {"GB18030"});
    row("Big5", tw, "Big5", {"Big5"});
    row("EUC-KR", ko, "EUC-KR", {"EUC-KR"});
    row("windows-1251", ru, "windows-1251", {"windows-1251"});
    row("KOI8-R", ru, "KOI8-R", {"KOI8-R"});
    row("windows-1256", ar, "windows-1256", {"windows-1256"});
    row("ISO-8859-6", ar, "ISO-8859-6", {"ISO-8859-6"});
    row("windows-1253", el, "windows-1253", {"windows-1253", "ISO-8859-7"});
    // Gate round 1 (m2, m4): Hebrew, and real Russian prose, which ICU scores
    // 28-31, at 20, 40 and 80 words.
    const QString he = QString::fromUtf8("עברית היא שפה שמית ממשפחת השפות האפרו-אסיאתיות. העברית היא השפה\n");
    row("windows-1255", he, "windows-1255", {"windows-1255", "ISO-8859-8"});
    const QString prose = QString::fromUtf8(
        "В начале было Слово, и Слово было у Бога. Однажды весною, в час небывало жаркого заката, в Москве, "
        "на Патриарших прудах, появились два гражданина. Первый из них, одетый в летнюю серенькую пару, был "
        "маленького роста, упитан, лыс, свою приличную шляпу");
    const QString ru20 = prose.section(QLatin1Char(' '), 0, 19) + QLatin1Char('\n');
    const QString ru40 = prose + QLatin1Char('\n');
    const QString ru80 = prose + QLatin1Char(' ') + prose + QLatin1Char('\n');
    row("prose 20w windows-1251", ru20, "windows-1251", {"windows-1251"});
    row("prose 40w windows-1251", ru40, "windows-1251", {"windows-1251"});
    row("prose 80w windows-1251", ru80, "windows-1251", {"windows-1251"});
    row("prose 40w KOI8-R", ru40, "KOI8-R", {"KOI8-R"});
}

// Gate round 1, M1: a CJK file holding a many-to-one code (it decodes, but
// re-encodes to other bytes) has a lossless alternative, ISO-8859-1, so it
// must open lossless and editable, never read-only in the CJK charset.
// m3: when ICU's top guess fails, a lower-ranked one in another script must
// not be taken instead.
void TestB4Detection::noLossyPickWhenLosslessExists_data()
{
    QTest::addColumn<QByteArray>("bytes");
    QTest::addColumn<QStringList>("forbidden");
    const QByteArray ja = "93fa967b8cea82cc8365834c8358836782c582b7814282b182ea82cd83658358836782c582b781420a"
                          "938c8b9e937382c98f5a82f182c582a282dc82b781420a8abf8e9a82c682d082e782aa82c882c6834a"
                          "835e834a836982f08e6782a282dc82b781420a";
    auto row = [](const char *name, const QByteArray &hex, const QStringList &forbidden) {
        QTest::newRow(name) << QByteArray::fromHex(hex) << forbidden;
    };
    row("cp932 hashigo-daka EEE0", ja + "eee00a", {"Shift_JIS"});
    row("Shift_JIS + ED40", ja + "ed400a", {"Shift_JIS"});
    row("Big5 + F9F9", "b36fac4fa440add3c163c5e9a4a4a4e5aabaa8d2a46ca143a7daadcca5bfa662b4fab8d5bd73bd58c0cb"
                       "b4faa1430aa578a55fac4fa578c657aabaabb0a5aba1430af9f9a2cca440a2cea4470a", {"Big5"});
    row("EUC-JP + 8FA2B7", "c6fccbdcb8eca4cea5c6a5ada5b9a5c8a4c7a4b9a1a3a4b3a4eca4cfa5c6a5b9a5c8a4c7a4b9a1a30a"
                           "c5ecb5fec5d4a4cbbdbba4f3a4c7a4a4a4dea4b9a1a30a8fa2b7a1c10a", {"EUC-JP"});
    row("GBK + 80", "d5e2cac7d2bbb8f6d6d0cec4cec4b1beb5c4c0fdd7d3a1a3ced2c3c7d5fdd4dab2e2cad4b1e0c2ebbcecb2e2"
                    "a1a30ab1b1bea9cac7d6d0b9fab5c4cad7b6bca1a30a800a", {"EUC-JP", "Shift_JIS", "Big5", "EUC-KR"});
    row("EUC-KR + A2E6", "bec8b3e7c7cfbcbcbfe42e20c0ccb0cdc0ba20c7d1b1b9beee20c5d8bdbac6aec0d4b4cfb4d92e0abcadbfef"
                         "c0ba20b4ebc7d1b9ceb1b9c0c720bcf6b5b5c0d4b4cfb4d92e0aa2e6a2e70a",
        {"GB18030", "EUC-JP", "Shift_JIS", "Big5"});
    row("Greek 1 word", "a2ede4f1e10a", {"windows-1256", "ISO-8859-6"});
    row("Russian 2 words", "c220ede0f7e0ebe50a", {"ISO-8859-5", "ISO-8859-7"});
}

void TestB4Detection::noLossyPickWhenLosslessExists()
{
    QFETCH(QByteArray, bytes);
    QFETCH(QStringList, forbidden);
    regression::TempDir dir;
    const QString path = dir.filePath("dup.txt");
    QVERIFY(regression::writeBytes(path, bytes));
    Document doc;
    QVERIFY(doc.load(path));
    QVERIFY2(!forbidden.contains(doc.encoding()), qPrintable(doc.encoding()));
    QVERIFY2(!doc.wasDecodedLossily(), qPrintable(doc.encoding()));
    QVERIFY(!doc.isReadOnly());
    QVERIFY(TextCodec::decode(bytes, doc.encoding()).lossless);
}

// Gate round 1, m1: windows-1252 leaves 0x81, 0x8D, 0x8F, 0x90 and 0x9D
// unassigned (ICU passes them through as C1 controls), so a file holding one
// is not windows-1252.
void TestB4Detection::unassignedWindows1252BytesAreNotWindows1252()
{
    QCOMPARE(CharsetDetector::detectCharset(QByteArray("\x93quoted\x94 \x80 5\n")).name, QString("windows-1252"));
    for (const char *b : {"\x81", "\x8D", "\x8F", "\x90", "\x9D"}) {
        const QByteArray bytes = QByteArray("\x93quoted\x94 ") + b + "\n";
        QCOMPARE(CharsetDetector::detectCharset(bytes).name, QString("ISO-8859-1"));
    }
}

// Each sample is detected as its charset (or an equivalent that decodes the
// same text), and opens editable with no loss.
void TestB4Detection::corpusDetectsOrDecodesLosslessly()
{
    QFETCH(QString, text);
    QFETCH(QString, encodeAs);
    QFETCH(QStringList, accepted);
    const EncodeResult encoded = TextCodec::encode(text, encodeAs);
    QVERIFY2(encoded.unmappable.isEmpty(), "sample not representable in its own charset");

    regression::TempDir dir;
    const QString path = dir.filePath("corpus.txt");
    QVERIFY(regression::writeBytes(path, encoded.bytes));
    Document doc;
    QVERIFY(doc.load(path));
    QVERIFY2(accepted.contains(doc.encoding()), qPrintable(doc.encoding()));
    QVERIFY2(!doc.wasDecodedLossily(), qPrintable(doc.encoding()));
    QVERIFY(!doc.isReadOnly());
    QCOMPARE(doc.text(), text);
}

// "a\0b\0c\n" is not UTF-16: it stays 8-bit, and an edit saves 8-bit bytes.
void TestB4Detection::oddNulsInShortFileAreNotUtf16()
{
    const QByteArray bytes("a\0b\0c\n", 6);
    QVERIFY2(!CharsetDetector::detectCharset(bytes).name.startsWith("UTF-16"),
             qPrintable(CharsetDetector::detectCharset(bytes).name));
    // Also with a second line and an even NUL count (still mostly NUL-free).
    const QByteArray twoLines("a\0b\0c\nd\0e\0f\n", 12);
    QVERIFY2(!CharsetDetector::detectCharset(twoLines).name.startsWith("UTF-16"),
             qPrintable(CharsetDetector::detectCharset(twoLines).name));

    regression::TempDir dir;
    const QString path = dir.filePath("nuls.txt");
    QVERIFY(regression::writeBytes(path, bytes));
    Document doc;
    QVERIFY(doc.load(path));
    QVERIFY2(!doc.encoding().startsWith("UTF-16"), qPrintable(doc.encoding()));
    QCOMPARE(doc.text(), QString::fromLatin1(bytes));
    QVERIFY(!doc.isReadOnly());
    doc.insert(0, QStringLiteral("x"));
    QCOMPARE(doc.save(), SaveResult::Ok);
    QCOMPARE(regression::readBytes(path), QByteArray("x") + bytes);
}

// The tightened heuristic still recognises ordinary BOM-less UTF-16 text.
void TestB4Detection::plausibleBomlessUtf16StillDetected()
{
    const QString text = QString::fromUtf8("Grüße — مرحبا 日本 😀\nsecond line\n");
    QStringEncoder le(QStringConverter::Utf16LE);
    QStringEncoder be(QStringConverter::Utf16BE);
    QCOMPARE(CharsetDetector::detectCharset(le.encode(text)).name, QString("UTF-16LE"));
    QCOMPARE(CharsetDetector::detectCharset(be.encode(text)).name, QString("UTF-16BE"));
    QStringEncoder shortLe(QStringConverter::Utf16LE);
    QCOMPARE(CharsetDetector::detectCharset(shortLe.encode(QStringLiteral("hi\n"))).name, QString("UTF-16LE"));
}

void TestB4Detection::openDetectsLanguageByNameExtensionShebang_data()
{
    QTest::addColumn<QString>("name");
    QTest::addColumn<QByteArray>("content");
    QTest::addColumn<QString>("language");
    auto row = [](const char *name, const char *content, const char *language) {
        QTest::newRow(name) << QString::fromLatin1(name) << QByteArray(content) << QString::fromLatin1(language);
    };
    row("Makefile", "all:\n\techo hi\n", "Makefile");
    row("GNUmakefile", "all:\n", "Makefile");
    row("rules.mk", "CFLAGS += -O2\n", "Makefile");
    row("CMakeLists.txt", "project(x)\n", "CMake");
    row("toolchain.cmake", "set(X 1)\n", "CMake");
    row(".gitignore", "build/\n", "Git");
    row(".gitattributes", "* text=auto\n", "Git");
    row(".editorconfig", "root = true\n", "EditorConfig");
    row("Dockerfile", "FROM debian\n", "Dockerfile");
    row("meson.build", "project('x')\n", "Meson");
    row("meson_options.txt", "option('a', type: 'boolean')\n", "Meson");
    row(".htaccess", "RewriteEngine On\n", "Apache");
    row("httpd.conf", "Listen 80\n", "Apache");
    row("tool.vsh", "println('hi')\n", "V");
    row("runme", "#!/usr/bin/env python3\nprint(1)\n", "Python");
    row("build-script", "#!/bin/sh\necho hi\n", "Bash");
    row("main.cpp", "int main() {}\n", "C++");
    row("chip.v", "module m; endmodule\n", "Verilog");
    row("view.m", "@interface V\n@end\n", "Objective-C");
    row("query.sql", "SELECT 1;\n", "SQL");
    // Gate round 1, M2: a dot-leading name with no name match keeps its suffix.
    row(".vimrc", "set number\n", "Vim");
    row("_vimrc", "set number\n", "Vim");
    // Gate round 2, n3: the suffix fallback itself, for a dot-leading name
    // that is not in the name table (".bash" -> "bash" -> Bash).
    row(".bash", "echo hi\n", "Bash");
    row("notes.txt", "hello\n", "Plain Text");
}

// MainWindow::openFile picks the language by file name, then extension, then
// shebang; Language > Auto-detect (full path) agrees.
void TestB4Detection::openDetectsLanguageByNameExtensionShebang()
{
    QFETCH(QString, name);
    QFETCH(QByteArray, content);
    QFETCH(QString, language);
    regression::TempDir dir;
    // A dotted directory, so a full-path lookup cannot borrow its "extension".
    QVERIFY(QDir(dir.path()).mkpath("proj.d"));
    const QString path = dir.filePath("proj.d/" + name);
    QVERIFY(regression::writeBytes(path, content));

    MainWindow mw;
    Editor *editor = mw.openFile(path);
    QVERIFY(editor);
    QCOMPARE(editor->document()->language(), language);
    QCOMPARE(LanguageManager::instance().detectLanguage(path, QString::fromUtf8(content)), language);
}

// Every resources/syntax definition is listed in the Language menu, resolves
// back to its own definition, and gives the editor a lexer.
void TestB4Detection::everyDefinitionResolvesAndIsInLanguageMenu()
{
    const QMap<QString, QString> defs = syntaxDefinitions();
    QCOMPARE(defs.size(), 96);
    MainWindow mw;
    const QStringList menu = languageMenuEntries(mw);
    QStringList missing;
    for (auto it = defs.cbegin(); it != defs.cend(); ++it) {
        const QString &display = it.value();
        if (!menu.contains(display))
            missing << display + " (not in menu)";
        if (!LanguageManager::instance().availableLanguages().contains(display))
            missing << display + " (not available)";
        if (LexerCatalog::definitionName(display) != it.key())
            missing << display + " -> " + LexerCatalog::definitionName(display);
        Document doc;
        doc.setText(QStringLiteral("x\n"));
        doc.setLanguage(display);
        Editor editor(&doc);
        const QByteArray lexer = lexerOf(&editor);
        if (lexer.isEmpty() || lexer == "null")
            missing << display + " (no lexer)";
    }
    QVERIFY2(missing.isEmpty(), qPrintable(missing.join(", ")));
}

// Unbalanced closing braces drive the Tcl fold level negative; LexTCL shifted
// it left (undefined behaviour, reported by UBSan in a sanitizer build).
void TestB4Detection::tclUnbalancedBracesFold()
{
    Document doc;
    doc.setText(QStringLiteral("}\n}\n}\n}\nputs x\n# c\n}\n"));
    doc.setLanguage(QStringLiteral("Tcl"));
    Editor editor(&doc);
    auto *sci = qobject_cast<ScintillaEditBase *>(static_cast<QObject *>(&editor));
    QCOMPARE(lexerOf(&editor), QByteArray("tcl"));
    sci->send(SCI_COLOURISE, 0, -1);
    QVERIFY(sci->send(SCI_GETFOLDLEVEL, 4) & SC_FOLDLEVELNUMBERMASK);
}

PRIMEEDIT_REGRESSION_MAIN(TestB4Detection)

#include "test_b4_detection.moc"
