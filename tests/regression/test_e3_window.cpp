// Batch E3 (QA pass 2, UI behaviour): Preferences and the Style Configurator,
// the theme loader, which pane File > New / Open use, and Begin/End Select
// after Reload from Disk. Every test drives a real, offscreen MainWindow.
#include "support.h"
#include "editor_driver.h"

#include "core/document.h"
#include "ui/editor.h"
#include "ui/mainwindow.h"
#include "ui/preferencesdialog.h"
#include "ui/tabwidget.h"
#include "ui/theme.h"
#include "ui/themeeditor.h"
#include "utils/settings.h"

#include <QComboBox>
#include <QDir>
#include <QInputDialog>
#include <QJsonDocument>
#include <QPushButton>
#include <QStandardPaths>
#include <QTimer>

namespace {

QString themesDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/themes");
}

QStringList themeNames()
{
    QStringList names;
    for (const Theme &t : ThemeManager::instance().themes())
        names << t.name;
    return names;
}

bool showActive(MainWindow &mw)
{
    mw.resize(1200, 800);
    mw.show();
    mw.activateWindow();
    return QTest::qWaitForWindowActive(&mw);
}

bool invoke(QObject *target, const char *slot)
{
    return QMetaObject::invokeMethod(target, slot, Qt::DirectConnection);
}

Editor *openWith(MainWindow &mw, const regression::TempDir &dir, const QString &name, const QByteArray &bytes)
{
    const QString path = dir.filePath(name);
    return regression::writeBytes(path, bytes) ? mw.openFile(path) : nullptr;
}

QPushButton *button(QWidget *dialog, const QString &text)
{
    for (QPushButton *b : dialog->findChildren<QPushButton *>()) {
        if (b->text().remove(QLatin1Char('&')) == text)
            return b;
    }
    return nullptr;
}

// Answers every QInputDialog that opens while it is alive with `text`.
class InputAnswerer
{
public:
    explicit InputAnswerer(const QString &text)
    {
        QObject::connect(&m_timer, &QTimer::timeout, [text]() {
            if (auto *input = qobject_cast<QInputDialog *>(QApplication::activeModalWidget())) {
                input->setTextValue(text);
                input->accept();
            }
        });
        m_timer.start(20);
    }

private:
    QTimer m_timer;
};

TabWidget *secondPane(MainWindow &mw)
{
    for (TabWidget *tw : mw.findChildren<TabWidget *>()) {
        if (tw != mw.tabWidget())
            return tw;
    }
    return nullptr;
}

// Preferences' theme combo: the one that lists the built-in themes.
QComboBox *themeCombo(PreferencesDialog *prefs)
{
    for (QComboBox *combo : prefs->findChildren<QComboBox *>()) {
        if (combo->findText(QStringLiteral("Monokai")) >= 0)
            return combo;
    }
    return nullptr;
}

bool focusIsIn(QWidget *pane)
{
    return pane && pane->isAncestorOf(QApplication::focusWidget());
}

void resetTheme()
{
    Settings::instance().setTheme(QStringLiteral("Default Light"));
    ThemeManager::instance().applyTheme(QStringLiteral("Default Light"));
}

} // namespace

class TestE3Window : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void openPreferencesKeepsAThemeSavedInTheStyleConfigurator();
    void preferencesStillAppliesAThemeChosenInIt();
    void savingTheActiveThemeReappliesIt();
    void unreadableThemeFileAddsNoNamelessTheme();
    void userFileNamedLikeABuiltInDoesNotReplaceIt();
    void builtInRenameDoesNotHideAFileWithThatName();
    void newAndOpenGoToTheActivePane();
    void closingPaneOnesLastTabStillRefillsPaneOne();
    void beginEndSelectStartIsClearedByReload();
};

void TestE3Window::initTestCase()
{
    // This suite empties its themes folder: only ever under ctest's HOME.
    if (!QDir::homePath().endsWith(QLatin1String("home-test_e3_window")))
        QFAIL("run through ctest only: HOME is not the suite's isolated home");
    QDir(themesDir()).removeRecursively();
    QVERIFY(QDir().mkpath(themesDir()));
    ThemeManager::instance().loadThemes();
}

// MAJOR (app QA): Preferences, open since before the save, wrote its stale
// combo text back on OK and undid the Style Configurator's theme.
void TestE3Window::openPreferencesKeepsAThemeSavedInTheStyleConfigurator()
{
    resetTheme();
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    QVERIFY(openWith(mw, dir, "a.cpp", "int a;\n"));
    QVERIFY(invoke(&mw, "showPreferences"));
    auto *prefs = mw.findChild<PreferencesDialog *>();
    QVERIFY(prefs && prefs->isVisible());
    QVERIFY(invoke(&mw, "showStyleConfigurator"));
    auto *dialog = mw.findChild<ThemeEditorDialog *>();
    QVERIFY(dialog && dialog->isVisible());
    dialog->findChild<ColorButton *>("color_background")->setColor(QColor("#336699"));
    button(dialog, "Apply")->click();
    {
        InputAnswerer answer("Stale Copy");  // "Default Light" is built-in: save a copy
        button(dialog, "Save Theme")->click();
    }
    button(dialog, "Close")->click();
    QCOMPARE(ThemeManager::instance().currentTheme().name, QStringLiteral("Stale Copy"));
    QComboBox *combo = themeCombo(prefs);
    QVERIFY(combo);
    qInfo() << "Preferences combo after the save:" << combo->currentText()
            << "lists Stale Copy:" << (combo->findText("Stale Copy") >= 0);
    button(prefs, "OK")->click();
    qInfo() << "after OK: active" << ThemeManager::instance().currentTheme().name
            << "Settings::theme" << Settings::instance().theme();
    QCOMPARE(ThemeManager::instance().currentTheme().name, QStringLiteral("Stale Copy"));
    QCOMPARE(Settings::instance().theme(), QStringLiteral("Stale Copy"));
    QCOMPARE(ThemeManager::instance().currentTheme().background, QColor("#336699"));
    QVERIFY(combo->findText("Stale Copy") >= 0);
}

// The other half of the fix: a theme picked in Preferences still applies.
void TestE3Window::preferencesStillAppliesAThemeChosenInIt()
{
    resetTheme();
    MainWindow mw;
    QVERIFY(showActive(mw));
    QVERIFY(invoke(&mw, "showPreferences"));
    auto *prefs = mw.findChild<PreferencesDialog *>();
    QVERIFY(prefs);
    QComboBox *combo = themeCombo(prefs);
    QVERIFY(combo && combo->currentText() == QStringLiteral("Default Light"));
    combo->setCurrentIndex(combo->findText("Monokai"));
    ThemeManager::instance().applyTheme(QStringLiteral("Nord"));  // a refresh keeps the pick
    QCOMPARE(combo->currentText(), QStringLiteral("Monokai"));
    button(prefs, "OK")->click();
    QCOMPARE(Settings::instance().theme(), QStringLiteral("Monokai"));
    QCOMPARE(ThemeManager::instance().currentTheme().name, QStringLiteral("Monokai"));
    resetTheme();
}

// m4: Save on the active theme wrote the file but left the old colours on
// screen until a restart (only an applied theme was re-applied).
void TestE3Window::savingTheActiveThemeReappliesIt()
{
    Theme mine = Theme::defaultDark();
    mine.name = "E3 Mine";
    QString error;
    QVERIFY2(ThemeManager::instance().saveTheme(mine, &error), qPrintable(error));
    Settings::instance().setTheme("E3 Mine");
    ThemeManager::instance().applyTheme("E3 Mine");
    MainWindow mw;
    QVERIFY(showActive(mw));
    QVERIFY(invoke(&mw, "showStyleConfigurator"));
    auto *dialog = mw.findChild<ThemeEditorDialog *>();
    QVERIFY(dialog && dialog->isVisible());
    dialog->findChild<ColorButton *>("color_background")->setColor(QColor("#123456"));
    button(dialog, "Save Theme")->click();
    button(dialog, "Close")->click();
    qInfo() << "saved:" << ThemeManager::instance().theme("E3 Mine").background.name()
            << " active:" << ThemeManager::instance().currentTheme().background.name();
    QCOMPARE(ThemeManager::instance().theme("E3 Mine").background, QColor("#123456"));
    QCOMPARE(ThemeManager::instance().currentTheme().background, QColor("#123456"));
    resetTheme();
}

// m2: the loader stored m_themes[theme.name] before checking that the file
// parsed and named a theme, so a broken file listed a theme named "".
void TestE3Window::unreadableThemeFileAddsNoNamelessTheme()
{
    QVERIFY(regression::writeBytes(themesDir() + "/broken.json", "{ not json"));
    ThemeManager::instance().loadThemes();
    const QStringList names = themeNames();
    qInfo() << "themes after load:" << names;
    QFile::remove(themesDir() + "/broken.json");
    QVERIFY2(!names.contains(QString()), "a theme with an empty name is listed");
}

// m3: a user file whose theme is named like a built-in replaced the built-in
// in memory. It is listed under "<name> (imported)", as Import names it, and
// its file is left as it is.
void TestE3Window::userFileNamedLikeABuiltInDoesNotReplaceIt()
{
    Theme fake = Theme::monokai();
    fake.background = QColor("#ff00ff");
    const QString path = themesDir() + "/x.json";
    const QByteArray bytes = QJsonDocument(fake.toJson()).toJson();
    QVERIFY(regression::writeBytes(path, bytes));
    ThemeManager::instance().loadThemes();
    ThemeManager::instance().loadThemes();  // a reload names it the same way
    const QColor bg = ThemeManager::instance().theme("Monokai").background;
    qInfo() << "Monokai background" << bg.name() << "(built-in" << Theme::monokai().background.name()
            << ") themes:" << themeNames();
    QCOMPARE(bg, Theme::monokai().background);
    QCOMPARE(ThemeManager::instance().theme("Monokai (imported)").background, QColor("#ff00ff"));
    QVERIFY(!themeNames().contains("Monokai (imported 2)"));
    QCOMPARE(regression::readBytes(path), bytes);
    QFile::remove(path);
}

// Gate m1: the built-in-named file became "Monokai (imported)"; a second
// file really named "Monokai (imported)" then replaced it in the list. A
// name another file already holds is renamed as Import would rename it.
void TestE3Window::builtInRenameDoesNotHideAFileWithThatName()
{
    Theme fake = Theme::monokai();
    fake.background = QColor("#ff00ff");
    Theme real = Theme::monokai();
    real.name = "Monokai (imported)";
    real.background = QColor("#00ff00");
    const QString first = themesDir() + "/x.json";   // listed first (name order)
    const QString second = themesDir() + "/y.json";
    const QByteArray firstBytes = QJsonDocument(fake.toJson()).toJson();
    const QByteArray secondBytes = QJsonDocument(real.toJson()).toJson();
    QVERIFY(regression::writeBytes(first, firstBytes));
    QVERIFY(regression::writeBytes(second, secondBytes));
    QStringList backgrounds;
    for (int load = 0; load < 2; ++load) {  // a reload lists the same names
        ThemeManager::instance().loadThemes();
        QStringList now;
        for (const Theme &t : ThemeManager::instance().themes()) {
            if (t.background == QColor("#ff00ff") || t.background == QColor("#00ff00"))
                now << t.name + "=" + t.background.name();
        }
        qInfo() << "load" << load << "imported themes:" << now;
        QVERIFY(load == 0 || now == backgrounds);
        backgrounds = now;
    }
    QCOMPARE(backgrounds.size(), 2);
    QCOMPARE(ThemeManager::instance().theme("Monokai").background, Theme::monokai().background);
    QCOMPARE(regression::readBytes(first), firstBytes);
    QCOMPARE(regression::readBytes(second), secondBytes);
    QFile::remove(first);
    QFile::remove(second);
}

// minor (app QA): File > New and File > Open added to pane 1 and moved focus
// there although pane 2 was the active view; Notepad++ uses the active view.
void TestE3Window::newAndOpenGoToTheActivePane()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    QVERIFY(openWith(mw, dir, "n1.txt", "one\n"));
    QVERIFY(openWith(mw, dir, "n2.txt", "two\n"));
    QVERIFY(invoke(&mw, "moveToOtherView"));
    TabWidget *two = secondPane(mw);
    QVERIFY(two && two->count() == 1);
    auto *right = qobject_cast<Editor *>(two->currentWidget());
    right->setFocus();
    QTRY_VERIFY(focusIsIn(two));
    const int paneOne = mw.tabWidget()->count();

    mw.newFile();
    qInfo() << "after New: pane 1" << mw.tabWidget()->count() << "pane 2" << two->count()
            << "focus in pane 2" << focusIsIn(two);
    QCOMPARE(two->count(), 2);
    QCOMPARE(mw.tabWidget()->count(), paneOne);
    QVERIFY(focusIsIn(two));

    Editor *opened = openWith(mw, dir, "n3.txt", "three\n");
    QVERIFY(opened);
    qInfo() << "after Open: pane 1" << mw.tabWidget()->count() << "pane 2" << two->count();
    QCOMPARE(two->indexOf(opened), 2);
    QCOMPARE(mw.tabWidget()->count(), paneOne);
    QVERIFY(focusIsIn(two));
}

// Guard: the one empty tab that closing pane 1's last tab leaves stays in
// pane 1 even while pane 2 has focus.
void TestE3Window::closingPaneOnesLastTabStillRefillsPaneOne()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *a = openWith(mw, dir, "c1.txt", "one\n");
    QVERIFY(openWith(mw, dir, "c2.txt", "two\n"));
    QVERIFY(invoke(&mw, "moveToOtherView"));
    TabWidget *two = secondPane(mw);
    QVERIFY(two && mw.tabWidget()->count() == 1 && mw.tabWidget()->widget(0) == a);
    two->currentWidget()->setFocus();
    QTRY_VERIFY(focusIsIn(two));
    emit mw.tabWidget()->tabCloseRequested(0);
    QCOMPARE(mw.tabWidget()->count(), 1);
    QCOMPARE(two->count(), 1);
}

// minor (app QA): the Begin/End Select start survived Reload from Disk (it
// was cleared only on textChanged, which a reload does not send).
void TestE3Window::beginEndSelectStartIsClearedByReload()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    QByteArray many;
    for (int i = 0; i < 20; ++i)
        many += "line " + QByteArray::number(i) + "\n";
    Editor *e = openWith(mw, dir, "be.txt", many);
    QVERIFY(e);
    moveTo(e, e->textLength());
    QVERIFY(invoke(&mw, "beginEndSelect"));
    QVERIFY(regression::writeBytes(dir.filePath("be.txt"), "tiny text\n"));
    mw.reloadFromDisk();
    QCOMPARE(e->toPlainText(), QStringLiteral("tiny text\n"));
    moveTo(e, 2);
    QVERIFY(invoke(&mw, "beginEndSelect"));
    qInfo() << "after reload: hasSelection" << e->hasSelection() << "length" << e->selectionLength();
    QVERIFY2(!e->hasSelection(), "Begin/End Select used a start set before the reload");
    moveTo(e, 6);
    QVERIFY(invoke(&mw, "beginEndSelect"));
    QCOMPARE(e->selectedText(), QStringLiteral("ny t"));
}

PRIMEEDIT_REGRESSION_MAIN(TestE3Window)
#include "test_e3_window.moc"
