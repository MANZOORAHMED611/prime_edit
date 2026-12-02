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

#include <unistd.h>

using namespace w3;

void TestW3StyleConfigurator::initTestCase()
{
    // Only ever under ctest's isolated HOME: a direct run would use the real
    // ~/.qttest, and this suite empties its themes folder (gate m1).
    if (!QDir::homePath().endsWith(QLatin1String("home-test_w3_style_configurator")))
        QFAIL("run through ctest only: HOME is not the suite's isolated home");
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
                            QStringLiteral("theme.json"), QStringLiteral("Imported theme.json"),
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
// m4: an imported theme with an empty name gets "Imported theme" (then the
// "(imported N)" rule), so it is recorded at load and can be deleted.
void TestW3StyleConfigurator::importedEmptyNameGetsAFallbackAndStaysDeletable()
{
    regression::TempDir src;
    const QString path = src.filePath(QStringLiteral("nameless.json"));
    QVERIFY(writeThemeFile(path, makeTheme(QString(), QColor("#a1a2a3"))));
    QString first;
    QString second;
    QVERIFY(ThemeManager::instance().importTheme(path, &first));
    QVERIFY(ThemeManager::instance().importTheme(path, &second));
    QVERIFY2(first.startsWith(QLatin1String("Imported theme")), qPrintable(first));
    QCOMPARE(second.startsWith(first + QLatin1String(" (imported")) || second.startsWith(QLatin1String("Imported theme (imported")), true);
    QVERIFY(first != second);
    ThemeManager::instance().loadThemes();
    const QStringList before = themeFiles();
    QVERIFY(ThemeManager::instance().deleteTheme(first));
    QVERIFY(ThemeManager::instance().deleteTheme(second));
    QCOMPARE(themeFiles().size(), before.size() - 2);
}

PRIMEEDIT_REGRESSION_MAIN(TestW3StyleConfigurator)
