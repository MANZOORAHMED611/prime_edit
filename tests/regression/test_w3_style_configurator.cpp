// W3: Style Configurator with safe theme-file writes
// (spec docs/superpowers/specs/2026-12-01-dead-code-wire-or-remove.md §3.3, §4, §5).
// On 1.1.5 the theme file name was built from the JSON "name": an imported
// theme named "../../x" wrote outside the themes folder, "A/B" failed, a
// loaded file whose name differed from its theme was never written back, and
// a symlinked theme file was written through. Writes were not atomic and
// followed the umask. Importing a built-in name overwrote the built-in, export
// wrote the saved copy instead of the edited one, and the Style Configurator
// action was hidden, with no Apply.
#include "test_w3_style_configurator.h"

#include "ui/editor.h"
#include "ui/mainwindow.h"
#include "utils/settings.h"

#include <QAction>
#include <QMenu>
#include <QMenuBar>
#include <QStatusBar>
#include <QTest>

#include <ScintillaEditBase.h>

#include <sys/stat.h>
#include <unistd.h>

using namespace w3;

namespace {

int modeOf(const QString &path)
{
    struct stat st;
    if (::stat(QFile::encodeName(path).constData(), &st) != 0)
        return -1;
    return static_cast<int>(st.st_mode & 07777);
}

sptr_t editorBack(Editor *e)
{
    auto *s = qobject_cast<ScintillaEditBase *>(static_cast<QObject *>(e));
    return s ? s->send(SCI_STYLEGETBACK, STYLE_DEFAULT) : -1;
}

sptr_t bgr(const QColor &c) { return sptr_t(c.red() | (c.green() << 8) | (c.blue() << 16)); }

QAction *styleConfiguratorAction(MainWindow &mw)
{
    for (QAction *top : mw.menuBar()->actions()) {
        if (!top->menu() || top->text().remove(QLatin1Char('&')) != QLatin1String("Settings"))
            continue;
        for (QAction *a : top->menu()->actions()) {
            if (a->text().remove(QLatin1Char('&')) == QLatin1String("Style Configurator..."))
                return a;
        }
    }
    return nullptr;
}

// A MainWindow whose applied theme and Settings::theme are "Default Light",
// with one editor open.
struct Window
{
    Window()
    {
        Settings::instance().setTheme(QStringLiteral("Default Light"));
        ThemeManager::instance().applyTheme(QStringLiteral("Default Light"));
        if (!mw.currentEditor())
            QMetaObject::invokeMethod(&mw, "newFile", Qt::DirectConnection);
    }
    ThemeEditorDialog *openDialog()
    {
        QAction *a = styleConfiguratorAction(mw);
        if (!a || !a->isVisible())
            return nullptr;
        a->trigger();
        auto *d = mw.findChild<ThemeEditorDialog *>();
        return d && d->isVisible() ? d : nullptr;
    }
    MainWindow mw;
};

} // namespace

class TestW3StyleConfigurator : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void init();
    void cleanup();

    // T1
    void importedNamesNeverEscapeTheThemesFolder();
    void loadedThemeIsWrittenBackToItsOwnFile();
    void loadedFileNamedUnlikeItsThemeKeepsItsName();
    void slugCollisionKeepsBothThemes();
    void deleteRemovesTheLoadedFile();
    void symlinkOutOfTheFolderIsNeverWritten();
    // T2
    void saveOntoReadOnlyFolderFailsReportsAndKeepsOldFile();
    void newThemeFileIsPrivate();
    // T3
    void savingUnderBuiltInNamePromptsAndDoesNotOverwrite();
    void importingExistingNamesRenamesAndSaysSo();
    // T4
    void exportWritesTheWorkingCopy();
    // T5
    void actionIsVisibleAndOpensTheDialog();
    void applyIsLiveAndWritesNothing();
    void closeOrEscapeAfterApplyRestores();
    void saveThenCloseKeepsTheThemeAndSetsSettings();
    // Missing colours (spec §3.3, last paragraph)
    void marginAndFeatureColoursAreEditable();
};

void TestW3StyleConfigurator::initTestCase()
{
    // The umask under which QA saw group-readable files (as in C4).
    ::umask(0002);
    // ModalScript answers widget dialogs only. A platform theme (CI's runner
    // has one) would open file dialogs natively, outside its reach, and the
    // Import/Export cases would wait forever.
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    // ctest keeps the isolated HOME between runs; every case expects the
    // themes folder of that HOME (never the real profile, support.h) empty.
    ::chmod(QFile::encodeName(themesDir()).constData(), 0700);
    QDir(themesDir()).removeRecursively();
}

void TestW3StyleConfigurator::init()
{
    QDir().mkpath(themesDir());
    ::chmod(QFile::encodeName(themesDir()).constData(), 0700);
}

void TestW3StyleConfigurator::cleanup()
{
    ::chmod(QFile::encodeName(themesDir()).constData(), 0700);
}

// T1 (b, c): hostile and degenerate names. Nothing appears outside the themes
// folder; the slugs follow §3.3 T1b.
void TestW3StyleConfigurator::importedNamesNeverEscapeTheThemesFolder()
{
    regression::TempDir src;
    const QStringList names = {QStringLiteral("../../escape"), QStringLiteral(".."), QString(),
                               QStringLiteral("../../../../../../escape"), QString(200, QLatin1Char('x'))};
    for (int i = 0; i < names.size(); ++i) {
        const QString path = src.filePath(QStringLiteral("in%1.json").arg(i));
        QVERIFY(writeThemeFile(path, makeTheme(names[i], QColor(10 * i, 20, 30))));
    }
    const QSet<QString> before = fileSnapshot();
    const QStringList filesBefore = themeFiles();
    for (int i = 0; i < names.size(); ++i)
        ThemeManager::instance().importTheme(src.filePath(QStringLiteral("in%1.json").arg(i)));
    const QSet<QString> after = fileSnapshot();
    QStringList escaped;
    const QString inside = QFileInfo(themesDir()).canonicalFilePath() + QLatin1Char('/');
    for (const QString &p : after - before) {
        if (!QFileInfo(p).canonicalFilePath().startsWith(inside))
            escaped << p;
    }
    for (const QString &p : escaped) {
        if (QFileInfo(p).fileName().startsWith(QLatin1String("escape")))
            QFile::remove(p);  // only a file this test made (1.1.5 behaviour)
    }
    QVERIFY2(escaped.isEmpty(), qPrintable(QStringLiteral("written outside: ") + escaped.join(QStringLiteral(", "))));
    QStringList added = themeFiles();
    for (const QString &f : filesBefore)
        added.removeAll(f);
    added.sort();
    QStringList expected = {QStringLiteral("escape.json"), QStringLiteral("escape-2.json"),
                            QStringLiteral("theme.json"), QStringLiteral("theme-2.json"),
                            QString(64, QLatin1Char('x')) + QStringLiteral(".json")};
    expected.sort();
    QCOMPARE(added, expected);
}

// T1a, the spec's non-ASCII round trip: Café.json stays Café.json.
void TestW3StyleConfigurator::loadedThemeIsWrittenBackToItsOwnFile()
{
    const QString path = themesDir() + QStringLiteral("/Café.json");
    QVERIFY(writeThemeFile(path, makeTheme(QStringLiteral("Café"), QColor("#101010"))));
    ThemeManager::instance().loadThemes();
    Theme t = ThemeManager::instance().theme(QStringLiteral("Café"));
    QCOMPARE(t.name, QStringLiteral("Café"));
    t.background = QColor("#abcdef");
    ThemeManager::instance().saveTheme(t);
    ThemeManager::instance().loadThemes();
    QCOMPARE(ThemeManager::instance().theme(QStringLiteral("Café")).background, QColor("#abcdef"));
    QCOMPARE(readThemeFile(path).background, QColor("#abcdef"));
    QStringList cafe = themeFiles().filter(QStringLiteral("Caf"));
    QCOMPARE(cafe, QStringList{QStringLiteral("Café.json")});
}

// T1a: a loaded theme is written to the path it came from, whatever its name.
void TestW3StyleConfigurator::loadedFileNamedUnlikeItsThemeKeepsItsName()
{
    const QString path = themesDir() + QStringLiteral("/my-dark-v2.json");
    QVERIFY(writeThemeFile(path, makeTheme(QStringLiteral("Midnight Ünïcode"), QColor("#202020"))));
    ThemeManager::instance().loadThemes();
    const QStringList before = themeFiles();
    Theme t = ThemeManager::instance().theme(QStringLiteral("Midnight Ünïcode"));
    t.background = QColor("#303132");
    ThemeManager::instance().saveTheme(t);
    QCOMPARE(themeFiles(), before);
    QCOMPARE(readThemeFile(path).background, QColor("#303132"));
}

// T1b: "A/B" and "AB" both slug to AB; the second gets a suffix.
void TestW3StyleConfigurator::slugCollisionKeepsBothThemes()
{
    const QStringList before = themeFiles();
    ThemeManager::instance().saveTheme(makeTheme(QStringLiteral("A/B"), QColor("#ff0000")));
    ThemeManager::instance().saveTheme(makeTheme(QStringLiteral("AB"), QColor("#0000ff")));
    QStringList added = themeFiles();
    for (const QString &f : before)
        added.removeAll(f);
    added.sort();
    QCOMPARE(added, (QStringList{QStringLiteral("AB-2.json"), QStringLiteral("AB.json")}));
    QCOMPARE(readThemeFile(themesDir() + QStringLiteral("/AB.json")).name, QStringLiteral("A/B"));
    QCOMPARE(readThemeFile(themesDir() + QStringLiteral("/AB-2.json")).name, QStringLiteral("AB"));
    ThemeManager::instance().loadThemes();
    QCOMPARE(ThemeManager::instance().theme(QStringLiteral("A/B")).background, QColor("#ff0000"));
    QCOMPARE(ThemeManager::instance().theme(QStringLiteral("AB")).background, QColor("#0000ff"));
}

// T1a: Delete removes the file the theme was loaded from, and nothing else.
void TestW3StyleConfigurator::deleteRemovesTheLoadedFile()
{
    const QString path = themesDir() + QStringLiteral("/to-delete.json");
    QVERIFY(writeThemeFile(path, makeTheme(QStringLiteral("Delete Me"), QColor("#404040"))));
    ThemeManager::instance().loadThemes();
    QStringList expected = themeFiles();
    expected.removeAll(QStringLiteral("to-delete.json"));
    QVERIFY(ThemeManager::instance().deleteTheme(QStringLiteral("Delete Me")));
    QVERIFY(!QFileInfo::exists(path));
    QCOMPARE(themeFiles(), expected);
}

// T1c: a theme file that is a symlink out of the folder is never written
// through, and never removed.
void TestW3StyleConfigurator::symlinkOutOfTheFolderIsNeverWritten()
{
    regression::TempDir outside;
    const QString target = outside.filePath(QStringLiteral("settings.json"));
    QVERIFY(writeThemeFile(target, makeTheme(QStringLiteral("Linked"), QColor("#505050"))));
    const QByteArray original = regression::readBytes(target);
    const QString link = themesDir() + QStringLiteral("/Linked.json");
    QFile::remove(link);
    QVERIFY(QFile::link(target, link));
    ThemeManager::instance().loadThemes();
    Theme t = ThemeManager::instance().theme(QStringLiteral("Linked"));
    QCOMPARE(t.name, QStringLiteral("Linked"));
    t.background = QColor("#515151");
    ThemeManager::instance().saveTheme(t);
    ThemeManager::instance().deleteTheme(QStringLiteral("Linked"));
    QCOMPARE(regression::readBytes(target), original);
    QVERIFY(QFileInfo(link).isSymLink());
    QFile::remove(link);
}

// T2: the folder is read-only: Save fails, says so, and the old file is
// byte-identical.
void TestW3StyleConfigurator::saveOntoReadOnlyFolderFailsReportsAndKeepsOldFile()
{
    const QString path = themesDir() + QStringLiteral("/readonly.json");
    QVERIFY(writeThemeFile(path, makeTheme(QStringLiteral("Read Only"), QColor("#606060"))));
    ThemeManager::instance().loadThemes();
    const QByteArray original = regression::readBytes(path);
    QCOMPARE(::chmod(QFile::encodeName(themesDir()).constData(), 0500), 0);

    ThemeEditorDialog dialog;
    Theme edited = ThemeManager::instance().theme(QStringLiteral("Read Only"));
    edited.background = QColor("#616161");
    dialog.setTheme(edited);
    QPushButton *save = button(&dialog, QStringLiteral("Save Theme"));
    QVERIFY(save);
    ModalScript script({dismiss()});
    save->click();
    QCOMPARE(regression::readBytes(path), original);
    QVERIFY2(script.boxIcons.contains(QMessageBox::Warning), qPrintable(script.seen.join(QStringLiteral(" | "))));
}

// T2: a new theme file is 0600 in a 0700 folder, whatever the umask.
void TestW3StyleConfigurator::newThemeFileIsPrivate()
{
    ::chmod(QFile::encodeName(themesDir()).constData(), 0775);
    ThemeManager::instance().saveTheme(makeTheme(QStringLiteral("Private"), QColor("#707070")));
    const QString path = themesDir() + QStringLiteral("/Private.json");
    QVERIFY(QFileInfo::exists(path));
    QCOMPARE(QString::number(modeOf(path), 8), QStringLiteral("600"));
    QCOMPARE(QString::number(modeOf(themesDir()), 8), QStringLiteral("700"));
}

// T3: Save under a built-in name asks for a new name; the built-in stays.
void TestW3StyleConfigurator::savingUnderBuiltInNamePromptsAndDoesNotOverwrite()
{
    ThemeEditorDialog dialog;
    Theme edited = Theme::monokai();
    edited.background = QColor("#123123");
    dialog.setTheme(edited);
    QPushButton *save = button(&dialog, QStringLiteral("Save Theme"));
    QVERIFY(save);
    {
        ModalScript cancel({answerInput(QString(), false)});
        save->click();
        QVERIFY2(!cancel.seen.isEmpty() && cancel.seen.first() == QLatin1String("QInputDialog"),
                 qPrintable(cancel.seen.join(QStringLiteral(" | "))));
    }
    QVERIFY(!QFileInfo::exists(themesDir() + QStringLiteral("/Monokai.json")));
    {
        ModalScript copy({answerInput(QStringLiteral("Monokai Mine")), dismiss()});
        save->click();
    }
    QVERIFY(!QFileInfo::exists(themesDir() + QStringLiteral("/Monokai.json")));
    QCOMPARE(ThemeManager::instance().theme(QStringLiteral("Monokai")).background, Theme::monokai().background);
    QCOMPARE(readThemeFile(themesDir() + QStringLiteral("/Monokai Mine.json")).background, QColor("#123123"));
    QCOMPARE(dialog.theme().name, QStringLiteral("Monokai Mine"));
}

// T3: importing a built-in or existing user name never overwrites: it becomes
// "<name> (imported)", "(imported 2)", and the status bar says so.
void TestW3StyleConfigurator::importingExistingNamesRenamesAndSaysSo()
{
    regression::TempDir src;
    const QString monokai = src.filePath(QStringLiteral("monokai.json"));
    QVERIFY(writeThemeFile(monokai, makeTheme(QStringLiteral("Monokai"), QColor("#0a0b0c"))));
    ThemeManager::instance().importTheme(monokai);
    QCOMPARE(ThemeManager::instance().theme(QStringLiteral("Monokai")).background, Theme::monokai().background);
    QCOMPARE(ThemeManager::instance().theme(QStringLiteral("Monokai (imported)")).background, QColor("#0a0b0c"));
    ThemeManager::instance().importTheme(monokai);
    QCOMPARE(ThemeManager::instance().theme(QStringLiteral("Monokai (imported 2)")).name,
             QStringLiteral("Monokai (imported 2)"));

    const QString user = themesDir() + QStringLiteral("/user-one.json");
    QVERIFY(writeThemeFile(user, makeTheme(QStringLiteral("User One"), QColor("#111111"))));
    ThemeManager::instance().loadThemes();
    const QByteArray userBytes = regression::readBytes(user);
    const QString again = src.filePath(QStringLiteral("again.json"));
    QVERIFY(writeThemeFile(again, makeTheme(QStringLiteral("User One"), QColor("#222222"))));

    Window w;
    ThemeEditorDialog *dialog = w.openDialog();
    QVERIFY(dialog);
    QPushButton *import = button(dialog, QStringLiteral("Import..."));
    QVERIFY(import);
    {
        ModalScript script({pickFile(again)});
        import->click();
    }
    QCOMPARE(regression::readBytes(user), userBytes);
    QCOMPARE(ThemeManager::instance().theme(QStringLiteral("User One (imported)")).background, QColor("#222222"));
    QVERIFY2(w.mw.statusBar()->currentMessage().contains(QLatin1String("User One (imported)")),
             qPrintable(w.mw.statusBar()->currentMessage()));
    dialog->close();
}

// T4: Export writes the colours being edited, not the saved copy.
void TestW3StyleConfigurator::exportWritesTheWorkingCopy()
{
    ThemeManager::instance().saveTheme(makeTheme(QStringLiteral("Exported"), QColor("#808080")));
    ThemeEditorDialog dialog;
    Theme edited = ThemeManager::instance().theme(QStringLiteral("Exported"));
    edited.background = QColor("#818283");
    dialog.setTheme(edited);
    regression::TempDir out;
    const QString path = out.filePath(QStringLiteral("export.json"));
    QPushButton *exportButton = button(&dialog, QStringLiteral("Export..."));
    QVERIFY(exportButton);
    {
        ModalScript script({pickFile(path), dismiss()});
        exportButton->click();
        QVERIFY2(QFileInfo::exists(path), qPrintable(script.seen.join(QStringLiteral(" | "))));
    }
    QCOMPARE(readThemeFile(path).background, QColor("#818283"));
}

// T5: Settings > Style Configurator... is visible and opens the dialog.
void TestW3StyleConfigurator::actionIsVisibleAndOpensTheDialog()
{
    Window w;
    QAction *a = styleConfiguratorAction(w.mw);
    QVERIFY(a);
    QVERIFY(a->isVisible());
    ThemeEditorDialog *dialog = w.openDialog();
    QVERIFY(dialog);
    QCOMPARE(dialog->theme().name, QStringLiteral("Default Light"));
    dialog->close();
}

// T5: Apply restyles open editors without writing a file or touching
// Settings::theme.
void TestW3StyleConfigurator::applyIsLiveAndWritesNothing()
{
    Window w;
    ThemeEditorDialog *dialog = w.openDialog();
    QVERIFY(dialog);
    const QStringList filesBefore = themeFiles();
    Theme edited = dialog->theme();
    edited.background = QColor("#0d0e0f");
    dialog->setTheme(edited);
    QPushButton *apply = button(dialog, QStringLiteral("Apply"));
    QVERIFY(apply);
    apply->click();
    QCOMPARE(editorBack(w.mw.currentEditor()), bgr(QColor("#0d0e0f")));
    QCOMPARE(themeFiles(), filesBefore);
    QCOMPARE(Settings::instance().theme(), QStringLiteral("Default Light"));
    dialog->close();
}

// T5: Close (and Esc) after an unsaved Apply restore Settings::theme's theme.
void TestW3StyleConfigurator::closeOrEscapeAfterApplyRestores()
{
    Window w;
    const sptr_t light = bgr(ThemeManager::instance().theme(QStringLiteral("Default Light")).background);
    for (int viaEscape = 0; viaEscape < 2; ++viaEscape) {
        ThemeEditorDialog *dialog = w.openDialog();
        QVERIFY(dialog);
        Theme edited = dialog->theme();
        edited.background = QColor("#0e0f10");
        dialog->setTheme(edited);
        QPushButton *apply = button(dialog, QStringLiteral("Apply"));
        QVERIFY(apply);
        apply->click();
        QCOMPARE(editorBack(w.mw.currentEditor()), bgr(QColor("#0e0f10")));
        if (viaEscape)
            QTest::keyClick(dialog, Qt::Key_Escape);
        else
            button(dialog, QStringLiteral("Close"))->click();
        QVERIFY(!dialog->isVisible());
        QCOMPARE(editorBack(w.mw.currentEditor()), light);
        QCOMPARE(ThemeManager::instance().currentTheme().name, QStringLiteral("Default Light"));
        QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    }
}

// T5: Apply, Save, Close keeps the colours and sets Settings::theme.
void TestW3StyleConfigurator::saveThenCloseKeepsTheThemeAndSetsSettings()
{
    const QString path = themesDir() + QStringLiteral("/kept.json");
    QVERIFY(writeThemeFile(path, makeTheme(QStringLiteral("Kept"), QColor("#909090"))));
    ThemeManager::instance().loadThemes();
    Window w;
    ThemeEditorDialog *dialog = w.openDialog();
    QVERIFY(dialog);
    Theme edited = ThemeManager::instance().theme(QStringLiteral("Kept"));
    edited.background = QColor("#919293");
    dialog->setTheme(edited);
    QPushButton *apply = button(dialog, QStringLiteral("Apply"));
    QVERIFY(apply);
    apply->click();
    {
        ModalScript script({dismiss()});
        button(dialog, QStringLiteral("Save Theme"))->click();
    }
    QCOMPARE(Settings::instance().theme(), QStringLiteral("Kept"));
    button(dialog, QStringLiteral("Close"))->click();
    QCOMPARE(editorBack(w.mw.currentEditor()), bgr(QColor("#919293")));
    QCOMPARE(readThemeFile(path).background, QColor("#919293"));
    Settings::instance().setTheme(QStringLiteral("Default Light"));
}

// §3.3: the margin, indent guide, whitespace, mark and brace colours are
// plain Theme fields, so the dialog edits them.
void TestW3StyleConfigurator::marginAndFeatureColoursAreEditable()
{
    ThemeEditorDialog dialog;
    dialog.setTheme(Theme::defaultLight());
    const QList<QPair<const char *, QColor Theme::*>> fields = {
        {"foldMarginBackground", &Theme::foldMarginBackground},
        {"bookmarkMarginBackground", &Theme::bookmarkMarginBackground},
        {"indentGuideColor", &Theme::indentGuideColor},
        {"whitespaceColor", &Theme::whitespaceColor},
        {"markHighlightColor", &Theme::markHighlightColor},
        {"bracketMatchBackground", &Theme::bracketMatchBackground},
        {"bracketErrorBackground", &Theme::bracketErrorBackground},
    };
    int shade = 1;
    for (const auto &field : fields) {
        auto *b = dialog.findChild<ColorButton *>(QStringLiteral("color_") + QLatin1String(field.first));
        QVERIFY2(b, field.first);
        const QColor c(shade, shade * 2, shade * 3);
        b->setColor(c);
        QCOMPARE(dialog.theme().*(field.second), c);
        ++shade;
    }
}

PRIMEEDIT_REGRESSION_MAIN(TestW3StyleConfigurator)
#include "test_w3_style_configurator.moc"
