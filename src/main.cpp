#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>
#include <QIcon>
#include <QMessageBox>
#include <QPixmap>
#include "ui/mainwindow.h"
#include "ui/editor.h"
#include "ui/recoverydialog.h"
#include "ui/theme.h"
#include "ui/tabwidget.h"
#include "core/document.h"
#include "utils/settings.h"
#include "utils/fileutils.h"
#include "core/session.h"
#include "core/pluginmanager.h"
#include "core/singleinstance.h"
#include "core/commandline.h"

namespace {

// Window icon at several sizes for proper WM display.
void setApplicationIcon(QApplication &app)
{
    QIcon appIcon;
    QPixmap iconPixmap(":/icons/prime_edit_icon.png");
    if (!iconPixmap.isNull()) {
        // Taskbar (48), titlebar (32) and small (16), plus larger sizes.
        for (int size : {256, 128, 64, 48, 32, 16}) {
            appIcon.addPixmap(iconPixmap.scaled(size, size, Qt::KeepAspectRatio,
                                                Qt::SmoothTransformation));
        }
    }
    app.setWindowIcon(appIcon);
    // The desktop filename gives the icon association in GNOME/KDE.
    app.setDesktopFileName("prime-edit");
}

// Notepad++ syntax (-n12 -c5 -p100 -lpython -ro) is accepted alongside the
// long options; see core/commandline.h.
LaunchRequest parseArguments(QApplication &app)
{
    QCommandLineParser parser;
    parser.setApplicationDescription("The editor for structured knowledge work");
    parser.addHelpOption();
    parser.addVersionOption();
    CommandLine::addOptions(parser);
    // --help and --version exit here, before the instance lock is touched.
    parser.process(CommandLine::normalizeNppArguments(app.arguments()));
    return CommandLine::request(parser);
}

// PrimeEdit's config and data hold drafts, recovery copies and an API key:
// every directory is 0700 (C4), created so and tightened if an older version
// left it wider. The organisation directory above each holds QSettings'
// PrimeEdit.conf, which is tightened to 0600 here.
void ensureDirectories()
{
    const QString configPath = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    const QString dataPath = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    for (const QString &app : {configPath, dataPath}) {
        const QFileInfo info(app);
        if (info.dir().dirName() == QCoreApplication::organizationName()) {
            FileUtils::ensurePrivateDir(info.absolutePath());
        }
    }
    FileUtils::ensurePrivateDir(configPath);
    FileUtils::ensurePrivateDir(dataPath);
    FileUtils::ensurePrivateDir(dataPath + "/recovery");
    FileUtils::ensurePrivateDir(dataPath + "/sessions");
    FileUtils::tightenPrivateFile(QSettings().fileName());
}

// Another instance holds the profile: hand it the files. On no answer, report
// and exit 1; never start a second writer of the same cache.
int forwardToRunningInstance(const LaunchRequest &request)
{
    if (SingleInstance::forward(request.files, request.options)) {
        return 0;
    }
    const QString message = QObject::tr("PrimeEdit is running but not responding.");
    qCritical("%s", qPrintable(message));
    const QString platform = QGuiApplication::platformName();
    if (platform != QLatin1String("offscreen") && platform != QLatin1String("minimal")) {
        QMessageBox::critical(nullptr, QObject::tr("PrimeEdit"), message);
    }
    return 1;
}

// The options apply to every file opened. With no file, a line still moves
// the current editor, as before.
void openRequested(MainWindow &window, const QStringList &files, const OpenOptions &options)
{
    for (const QString &file : files) {
        window.applyOpenOptions(window.openFile(file), options);
    }
    if (files.isEmpty() && options.line > 0) {
        window.goToLine(options.line);
    }
}

// Drafts on every launch; saved files only under the preference; then the
// command line. The initial empty "Untitled" tab is closed as before.
void restoreAndOpen(MainWindow &window, const LaunchRequest &request)
{
    Session::instance().restoreDrafts(&window);
    if (Settings::instance().restoreSession()) {
        Session::instance().restoreFiles(&window);
    }
    openRequested(window, request.files, request.options);
    if (window.tabWidget()->count() > 1) {
        Editor *first = qobject_cast<Editor*>(window.tabWidget()->widget(0));
        if (first && first->document() && first->document()->isUntitled()
            && first->toPlainText().isEmpty()) {
            window.closeFile(0);
        }
    }
}

} // namespace

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setApplicationName("PrimeEdit");
    app.setApplicationVersion(QStringLiteral(PRIMEEDIT_VERSION));
    app.setOrganizationName("PrimeEdit");
    app.setOrganizationDomain("primeedit.dev");
    setApplicationIcon(app);

    const LaunchRequest request = parseArguments(app);
    ensureDirectories();

    // Spec 9.1 startup order: lock, socket, cache recovery, then settings
    // (whose corrupt-file copy is a write), then the window.
    SingleInstance instance;
    if (!instance.acquire()) {
        return forwardToRunningInstance(request);
    }
    if (!instance.listen()) {
        qWarning("Single-instance socket unavailable; later launches will not forward.");
    }
    Session::instance().recoverCacheDirectories();
    Settings::instance().load();
    ThemeManager::instance().loadThemes();
    ThemeManager::instance().applyTheme(Settings::instance().theme());

    MainWindow mainWindow;
    mainWindow.show();
    PluginManager::instance().loadPlugins();
    restoreAndOpen(mainWindow, request);
    // Only after restore: a modal dialog there runs a nested event loop, and a
    // running timer would write a half-restored file list (spec P1.10 3.4).
    mainWindow.setSessionAutosaveEnabled(true);

    // A launch forwarded while restore ran was acked and held by SingleInstance;
    // connecting delivers it now, after the drafts and command-line files.
    QObject::connect(&instance, &SingleInstance::openRequested, &mainWindow,
                     [&mainWindow](const QStringList &files, const OpenOptions &options) {
                         openRequested(mainWindow, files, options);
                         mainWindow.raise();
                         mainWindow.activateWindow();
                     }, Qt::QueuedConnection);

    return app.exec();
}
