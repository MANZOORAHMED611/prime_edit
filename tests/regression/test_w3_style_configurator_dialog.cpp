// W3 Style Configurator dialog cases (T5, the added colours), split from
// test_w3_style_configurator.cpp for the 500-line file limit.
#include "test_w3_style_configurator.h"

using namespace w3;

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

namespace {

PreferencesDialog *openPreferences(MainWindow &mw)
{
    QMetaObject::invokeMethod(&mw, "showPreferences", Qt::DirectConnection);
    auto *prefs = mw.findChild<PreferencesDialog *>();
    return prefs && prefs->isVisible() ? prefs : nullptr;
}

} // namespace

// M1: Preferences opened before a Style Configurator save still lists the
// saved theme, and its OK keeps it as Settings::theme.
void TestW3StyleConfigurator::preferencesKeepsAThemeSavedInTheStyleConfigurator()
{
    const QString path = themesDir() + QStringLiteral("/fresh.json");
    QVERIFY(writeThemeFile(path, makeTheme(QStringLiteral("Fresh Pref"), QColor("#a0a0a0"))));
    Window w;
    PreferencesDialog *prefs = openPreferences(w.mw);
    QVERIFY(prefs);
    prefs->close();
    ThemeManager::instance().loadThemes();
    ThemeEditorDialog *dialog = w.openDialog();
    QVERIFY(dialog);
    dialog->setTheme(ThemeManager::instance().theme(QStringLiteral("Fresh Pref")));
    button(dialog, QStringLiteral("Apply"))->click();
    button(dialog, QStringLiteral("Save Theme"))->click();
    button(dialog, QStringLiteral("Close"))->click();
    QCOMPARE(Settings::instance().theme(), QStringLiteral("Fresh Pref"));
    prefs = openPreferences(w.mw);
    QVERIFY(prefs);
    static_cast<QDialog *>(prefs)->accept();
    QCOMPARE(Settings::instance().theme(), QStringLiteral("Fresh Pref"));
    Settings::instance().setTheme(QStringLiteral("Default Light"));
}

// m2: Apply X, Load Y, Save Y writes Y but does not make it active; Close
// then restores the active theme.
void TestW3StyleConfigurator::savingAnotherThemeAfterApplyDoesNotActivateIt()
{
    Window w;
    const sptr_t light = bgr(ThemeManager::instance().theme(QStringLiteral("Default Light")).background);
    ThemeEditorDialog *dialog = w.openDialog();
    QVERIFY(dialog);
    dialog->setTheme(makeTheme(QStringLiteral("Applied X"), QColor("#b0b1b2")));
    button(dialog, QStringLiteral("Apply"))->click();
    dialog->setTheme(makeTheme(QStringLiteral("Loaded Y"), QColor("#c0c1c2")));
    button(dialog, QStringLiteral("Save Theme"))->click();
    QCOMPARE(readThemeFile(themesDir() + QStringLiteral("/Loaded Y.json")).background, QColor("#c0c1c2"));
    QCOMPARE(Settings::instance().theme(), QStringLiteral("Default Light"));
    button(dialog, QStringLiteral("Close"))->click();
    QCOMPARE(editorBack(w.mw.currentEditor()), light);
    Settings::instance().setTheme(QStringLiteral("Default Light"));
}
