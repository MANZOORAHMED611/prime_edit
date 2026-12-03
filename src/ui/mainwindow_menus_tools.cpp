// The Encoding, Language, Settings, Tools, Macro, Run, Git, Plugins and Help
// menus, the dialogs they open, and the macro commands.
#include "mainwindow.h"
#include "editor.h"
#include "theme.h"
#include "preferencesdialog.h"
#include "commandpalette.h"
#include "macrodialog.h"
#include "themeeditor.h"
#include "core/document.h"
#include "core/macrorecorder.h"
#include "core/pluginmanager.h"
#include "syntax/languagemanager.h"

#include <QActionGroup>
#include <QApplication>
#include <QDesktopServices>
#include <QDir>
#include <QInputDialog>
#include <QMessageBox>
#include <QPointer>
#include <QStandardPaths>
#include <QUrl>

void MainWindow::setupEncodingMenu()
{
    m_encodingMenu = menuBar()->addMenu(tr("&Encoding"));
    QActionGroup *encGroup = new QActionGroup(this);

    QAction *encUtf8 = m_encodingMenu->addAction(tr("Encode in UTF-8"), this, &MainWindow::convertToUTF8);
    encUtf8->setData(QStringLiteral("UTF-8"));
    encGroup->addAction(encUtf8);

    QAction *encUtf8Bom = m_encodingMenu->addAction(tr("Encode in UTF-8-BOM"), this, &MainWindow::convertToUTF8BOM);
    encUtf8Bom->setData(QStringLiteral("UTF-8-BOM"));
    encGroup->addAction(encUtf8Bom);

    QAction *encAnsi = m_encodingMenu->addAction(tr("Encode in ANSI"), this, &MainWindow::convertToANSI);
    encAnsi->setData(QStringLiteral("ISO-8859-1"));
    encGroup->addAction(encAnsi);

    QAction *encUcs2Be = m_encodingMenu->addAction(tr("Encode in UCS-2 BE BOM"), this, &MainWindow::convertToUCS2BE);
    encUcs2Be->setData(QStringLiteral("UTF-16BE-BOM"));
    encGroup->addAction(encUcs2Be);

    QAction *encUcs2Le = m_encodingMenu->addAction(tr("Encode in UCS-2 LE BOM"), this, &MainWindow::convertToUCS2LE);
    encUcs2Le->setData(QStringLiteral("UTF-16LE-BOM"));
    encGroup->addAction(encUcs2Le);
}

void MainWindow::setupLanguageMenu()
{
    m_languageMenu = menuBar()->addMenu(tr("&Language"));
    m_languageMenu->setStyleSheet("QMenu { max-height: 600px; }");
    QAction *autoDetect = m_languageMenu->addAction(tr("Auto-detect"));
    connect(autoDetect, &QAction::triggered, this, [this]() {
        Editor *e = currentEditor();
        if (!e || !e->document()) return;
        QString detected = LanguageManager::instance().detectLanguage(
            e->document()->filePath(), e->toPlainText());
        e->setLanguage(detected);
    });
    m_languageMenu->addSeparator();

    // Group languages into categorized submenus to avoid one massive list
    QStringList langs = LanguageManager::instance().availableLanguages();
    std::sort(langs.begin(), langs.end());

    // Split into alphabetical submenus
    QMap<QChar, QMenu*> letterMenus;
    for (const QString &lang : langs) {
        QChar letter = lang.at(0).toUpper();
        if (!letterMenus.contains(letter)) {
            QString label = QString("%1...").arg(letter);
            letterMenus[letter] = m_languageMenu->addMenu(label);
        }
        QAction *a = letterMenus[letter]->addAction(lang);
        connect(a, &QAction::triggered, this, [this, lang]() {
            Editor *e = currentEditor();
            if (e) e->setLanguage(lang);
        });
    }
}

void MainWindow::setupSettingsMenu()
{
    QMenu *settingsMenu = menuBar()->addMenu(tr("&Settings"));
    settingsMenu->addAction(tr("&Preferences..."), this, &MainWindow::showPreferences);
    settingsMenu->addAction(tr("&Style Configurator..."), this, &MainWindow::showStyleConfigurator);
    // Not built yet: hidden for 1.1.0 rather than shown permanently disabled.
    settingsMenu->addAction(tr("&Shortcut Mapper..."))->setVisible(false);
}

void MainWindow::setupToolsMenu()
{
    m_toolsMenu = menuBar()->addMenu(tr("&Tools"));

    QAction *commandPaletteAction = m_toolsMenu->addAction(tr("Command &Palette..."), this, &MainWindow::showCommandPalette);
    commandPaletteAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_P));

    m_toolsMenu->addSeparator();
    QAction *evalAction = m_toolsMenu->addAction(
        tr("&Evaluate Selection"), this, &MainWindow::evaluateSelection);
    evalAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_E));
    m_toolsMenu->addAction(
        tr("Configure &Endpoint..."), this, &MainWindow::configureEndpoint);
    m_toolsMenu->addSeparator();
    m_toolsMenu->addAction(
        tr("&Plugins..."), this, &MainWindow::showPluginDialog);
    setupNppToolsMenu();  // MD5/SHA, MIME Tools, Converter
}

void MainWindow::setupMacroMenu()
{
    QMenu *macroMenu = menuBar()->addMenu(tr("&Macro"));
    macroMenu->addAction(tr("Start &Recording"), this, &MainWindow::startRecordingMacro, QKeySequence(Qt::Key_F9));
    macroMenu->addAction(tr("&Stop Recording"), this, &MainWindow::stopRecordingMacro, QKeySequence(Qt::SHIFT | Qt::Key_F9));
    macroMenu->addAction(tr("&Playback"), this, &MainWindow::playbackMacro, QKeySequence(Qt::Key_F10));
    macroMenu->addAction(tr("Run &Multiple Times..."), this, &MainWindow::runMacroMultipleTimes);
    macroMenu->addSeparator();
    macroMenu->addAction(tr("Save Macro..."), this, &MainWindow::saveMacro);
    macroMenu->addAction(tr("Load Macro..."), this, &MainWindow::loadMacro);
}

void MainWindow::setupRunMenu()
{
    QMenu *runMenu = menuBar()->addMenu(tr("&Run"));
    runMenu->addAction(tr("&Launch in Terminal"), this, &MainWindow::launchInTerminal);
    runMenu->addAction(tr("Open Containing &Folder"), this, qOverload<>(&MainWindow::openContainingFolder));
}

void MainWindow::setupGitMenu()
{
    m_gitMenu = menuBar()->addMenu(tr("&Git"));

    QAction *gitCommitAction = m_gitMenu->addAction(
        tr("&Commit..."), this, &MainWindow::gitCommit);
    gitCommitAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_G));

    m_gitMenu->addAction(
        tr("Switch &Branch..."), this, &MainWindow::gitBranchSwitch);

    m_gitMenu->addSeparator();
    m_gitMenu->addAction(tr("&Refresh Branch"), this, &MainWindow::updateGitBranch);
}

void MainWindow::setupPluginsMenu()
{
    QMenu *pluginsMenu = menuBar()->addMenu(tr("&Plugins"));

    QStringList pluginNames = PluginManager::instance().pluginNames();
    if (pluginNames.isEmpty()) {
        pluginsMenu->addAction(tr("(No plugins loaded)"))->setEnabled(false);
    } else {
        for (const QString &name : pluginNames) {
            QAction *action = pluginsMenu->addAction(name);
            action->setCheckable(true);
            action->setChecked(true);
        }
    }

    pluginsMenu->addSeparator();
    pluginsMenu->addAction(tr("Open Plugin &Directory..."), this, [this]() {
        QString dir = QStandardPaths::writableLocation(
            QStandardPaths::AppConfigLocation) + "/plugins";
        QDir().mkpath(dir);
        QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
    });
}

void MainWindow::setupHelpMenu()
{
    m_helpMenu = menuBar()->addMenu(tr("?"));

    m_helpMenu->addAction(tr("&About PrimeEdit"), this, &MainWindow::showAbout);
    m_helpMenu->addAction(tr("About &Qt"), qApp, &QApplication::aboutQt);
}

QString MainWindow::aboutText()
{
    // nowrap: the narrow About box otherwise breaks the name from the version.
    return tr("<h2 style=\"white-space:nowrap\">PrimeEdit %2</h2>"
              "<p>A fast, native text editor for Linux.</p>"
              "<p>Built with Qt %1</p>").arg(QT_VERSION_STR, QCoreApplication::applicationVersion());
}

void MainWindow::showAbout()
{
    QMessageBox::about(this, tr("About PrimeEdit"), aboutText());
}

void MainWindow::showPreferences()
{
    if (!m_preferencesDialog) {
        m_preferencesDialog = new PreferencesDialog(this);
    }
    m_preferencesDialog->show();
    m_preferencesDialog->raise();
    m_preferencesDialog->activateWindow();
}

// Settings > Style Configurator (spec 2026-12-01 §3.3 T5). Modeless, as in
// Notepad++; one per window, reopened on the theme that is active now.
void MainWindow::showStyleConfigurator()
{
    auto *dialog = findChild<ThemeEditorDialog *>();
    if (!dialog) {
        dialog = new ThemeEditorDialog(this);
    }
    if (!dialog->isVisible()) {
        dialog->setTheme(ThemeManager::instance().currentTheme());
    }
    dialog->show();
    dialog->raise();
    dialog->activateWindow();
}

void MainWindow::showCommandPalette()
{
    if (!m_commandPalette) {
        m_commandPalette = new CommandPalette(this);
        populateCommandPalette();
    }
    m_commandPalette->showAndFocus();
}

void MainWindow::startRecordingMacro()
{
    MacroRecorder::instance().startRecording();
    statusBar()->showMessage(tr("Recording macro... (Shift+F9 to stop)"), 0);
}

void MainWindow::stopRecordingMacro()
{
    MacroRecorder::instance().stopRecording();
    QString desc = MacroRecorder::instance().currentMacroDescription();
    statusBar()->showMessage(tr("Macro recording stopped: %1").arg(desc), 5000);
}

void MainWindow::playbackMacro()
{
    Editor *editor = currentEditor();
    if (!editor) {
        QMessageBox::warning(this, tr("Playback Macro"),
                             tr("No active editor to playback macro."));
        return;
    }

    if (MacroRecorder::instance().isRecording()) {
        QMessageBox::warning(this, tr("Playback Macro"),
                             tr("Cannot playback while recording. Stop recording first."));
        return;
    }

    MacroRecorder::instance().playback(editor);
    statusBar()->showMessage(tr("Macro playback complete"), 3000);
}

void MainWindow::saveMacro()
{
    bool ok;
    QString name = QInputDialog::getText(this, tr("Save Macro"),
                                          tr("Macro name:"), QLineEdit::Normal,
                                          "", &ok);
    if (ok && !name.isEmpty()) {
        MacroRecorder::instance().saveMacro(name);
        statusBar()->showMessage(tr("Macro saved: %1").arg(name), 3000);
    }
}

void MainWindow::loadMacro()
{
    QStringList macros = MacroRecorder::instance().savedMacroNames();
    if (macros.isEmpty()) {
        QMessageBox::information(this, tr("Load Macro"),
                                  tr("No saved macros found."));
        return;
    }

    bool ok;
    QString name = QInputDialog::getItem(this, tr("Load Macro"),
                                          tr("Select macro:"), macros,
                                          0, false, &ok);
    if (ok && !name.isEmpty()) {
        MacroRecorder::instance().loadMacro(name);
        QString desc = MacroRecorder::instance().currentMacroDescription();
        statusBar()->showMessage(tr("Macro loaded: %1 - %2").arg(name, desc), 5000);
    }
}

void MainWindow::runMacroMultipleTimes()
{
    MacroDialog dialog(this);
    if (dialog.exec() != QDialog::Accepted) return;

    // A run can close the editor (playback processes events): stop then.
    QPointer<Editor> editor = currentEditor();
    if (!editor) return;

    if (dialog.runUntilEnd()) {
        int lastLine = editor->lineCount();
        while (editor && editor->currentLine() < lastLine) {
            int prevLine = editor->currentLine();
            MacroRecorder::instance().playback(editor);
            if (!editor || editor->currentLine() == prevLine) break;
        }
    } else {
        for (int i = 0; i < dialog.runCount() && editor; ++i) {
            MacroRecorder::instance().playback(editor);
        }
    }
}
