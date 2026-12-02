// C4: privacy and resource limits (QA on 1.1.1).
// 1. The LLM endpoint API key was written to eval-endpoint.json at 0664 in a
//    0775 directory, and any http:// URL was accepted, so the Bearer key could
//    travel unencrypted to a remote host.
// 2. Drafts, recovery copies, the session files and settings.json of a 0600
//    file were written 0664 in 0775 directories: wider than the original.
// 3. "autoSaveInterval": 0 in settings.json started a 0 ms timer that pinned a
//    core; fontSize -40 and other out-of-range numbers were accepted as is.
// 4. A disabled plugin's code still ran: QPluginLoader::instance() loaded the
//    library and built its root object before the enabled check. Plugins were
//    also loaded twice (MainWindow and main.cpp), and from any directory,
//    including a world-writable one.
// 5. Evaluate Selection sent the selection at once, with no confirmation and
//    no request timeout: an endpoint that never answered hung it for good.
// The permission cases run with umask 0002 set explicitly (initTestCase), the
// umask under which QA saw group-readable files.
#include "support.h"

#include "core/document.h"
#include "core/llmevaluator.h"
#include "core/pluginmanager.h"
#include "core/session.h"
#include "editor_driver.h"
#include "ui/editor.h"
#include "ui/mainwindow.h"
#include "utils/fileutils.h"
#include "utils/settings.h"

#include <QAbstractButton>
#include <QCryptographicHash>
#include <QMessageBox>
#include <QPointer>
#include <QProcess>
#include <QTemporaryDir>
#include <QSettings>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QDir>
#include <QFileInfo>
#include <QSignalSpy>
#include <QStandardPaths>

#include <sys/stat.h>
#include <unistd.h>

namespace {

// Permission bits of a path, or -1 if it cannot be stat'ed.
int modeOf(const QString &path)
{
    struct stat st;
    if (::stat(QFile::encodeName(path).constData(), &st) != 0)
        return -1;
    return static_cast<int>(st.st_mode & 07777);
}

QString octal(int mode) { return QString::number(mode, 8); }

QString configDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
}

QString dataDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
}

// Creates `dir` if needed and widens it to 0775, as 1.1.1 left it.
void makeWideDir(const QString &dir)
{
    QDir().mkpath(dir);
    ::chmod(QFile::encodeName(dir).constData(), 0775);
}

// Creates `path` with mode 0664, as 1.1.1 left it.
void makeWideFile(const QString &path, const QByteArray &bytes)
{
    regression::writeBytes(path, bytes);
    ::chmod(QFile::encodeName(path).constData(), 0664);
}

// A copy of the probe plugin in `dir`, and a fresh marker file for its runs.
struct ProbePlugin {
    QString path;
    QString marker;

    ProbePlugin(const QString &dir, const QString &markerDir,
                const QString &source = QStringLiteral(C4_PROBE_PLUGIN))
        : path(dir + QLatin1Char('/') + QFileInfo(source).fileName()),
          marker(markerDir + QStringLiteral("/runs.txt"))
    {
        QFile::remove(marker);
        QFile::copy(source, path);
        qputenv("C4_PROBE_MARKER", QFile::encodeName(marker));
    }
    QByteArray runs() const { return regression::readBytes(marker); }
};

// Answers every message box that opens with `answer`, keeping its text.
struct MessageBoxAnswerer {
    QMessageBox::StandardButton answer;
    QStringList seen;
    QTimer timer;

    explicit MessageBoxAnswerer(QMessageBox::StandardButton button) : answer(button)
    {
        timer.setInterval(20);
        QObject::connect(&timer, &QTimer::timeout, [this]() {
            auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            if (!box || !box->button(answer))
                return;
            seen.append(box->text());
            box->button(answer)->click();
        });
        timer.start();
    }
};

// A local "model" that accepts connections and never answers.
struct SilentServer {
    QTcpServer server;
    QList<QPointer<QTcpSocket>> clients;

    SilentServer()
    {
        server.listen(QHostAddress::LocalHost, 0);
        QObject::connect(&server, &QTcpServer::newConnection, [this]() {
            while (QTcpSocket *socket = server.nextPendingConnection())
                clients.append(socket);
        });
    }
    QString url() const
    {
        return QStringLiteral("http://127.0.0.1:%1/api/generate").arg(server.serverPort());
    }
    // True if a request arrived within `ms`.
    bool requested(int ms)
    {
        const int before = clients.size();
        QTRY_LOOP_IMPL(clients.size() > before, ms, 20);
        return clients.size() > before;
    }
};

QString endpointPath() { return configDir() + QStringLiteral("/eval-endpoint.json"); }

#define COMPARE_MODE(path, expected) \
    QVERIFY2(modeOf(path) == (expected), \
             qPrintable(QStringLiteral("%1 has mode %2, expected %3") \
                            .arg(path, octal(modeOf(path)), octal(expected))))

} // namespace

class TestC4Privacy : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void endpointKeyFileIsPrivate();
    void endpointRefusesPlainHttpToRemoteHost();
    void endpointUrlRules();
    void draftsAndRecoveryArePrivate();
    void settingsAndSessionFilesArePrivate();
    void startupTightensProfile();
    void numericSettingsAreClamped_data();
    void numericSettingsAreClamped();
    void numericSettersAreClamped();
    void disabledPluginCodeNeverRuns();
    void pluginsLoadOnce();
    void unsafePluginDirectoryIsSkipped();
    void unnamedPluginCanBeReenabled();
    void evaluationTimesOut();
    void localModelsGetLongerTimeout();
    void evaluationAsksOncePerEndpoint();
};

void TestC4Privacy::initTestCase()
{
    ::umask(0002);
}

// Bug 1: the key file is 0600 and its directory 0700, created that way and
// tightened when they already exist with wider modes.
void TestC4Privacy::endpointKeyFileIsPrivate()
{
    QFile::remove(endpointPath());
    QDir().mkpath(configDir());
    ::chmod(QFile::encodeName(configDir()).constData(), 0775);

    EvalEndpoint endpoint;
    endpoint.apiKey = QStringLiteral("sk-c4-secret");
    endpoint.type = EvalEndpoint::OpenAICompatible;
    endpoint.url = QStringLiteral("https://api.example.com/v1/chat/completions");
    LLMEvaluator::saveEndpoint(endpoint);
    COMPARE_MODE(endpointPath(), 0600);
    COMPARE_MODE(configDir(), 0700);
    QCOMPARE(LLMEvaluator::loadEndpoint().apiKey, QStringLiteral("sk-c4-secret"));

    // A key file left group-readable by an older version is tightened on load.
    ::chmod(QFile::encodeName(endpointPath()).constData(), 0664);
    QCOMPARE(LLMEvaluator::loadEndpoint().apiKey, QStringLiteral("sk-c4-secret"));
    COMPARE_MODE(endpointPath(), 0600);
    QFile::remove(endpointPath());
}

// Bug 1: http is refused for a non-loopback host, with an error that names
// https, and nothing is sent. 192.0.2.1 is TEST-NET-1 (RFC 5737), never routed.
void TestC4Privacy::endpointRefusesPlainHttpToRemoteHost()
{
    LLMEvaluator evaluator;
    QSignalSpy errors(&evaluator, &LLMEvaluator::errorOccurred);
    EvalEndpoint endpoint;
    endpoint.apiKey = QStringLiteral("sk-c4-secret");
    endpoint.url = QStringLiteral("http://192.0.2.1/api/generate");
    evaluator.evaluate(QStringLiteral("private text"), endpoint);
    QVERIFY2(errors.count() == 1 || errors.wait(1000), "no error for plain http to a remote host");
    const QString message = errors.first().first().toString();
    QVERIFY2(message.contains(QStringLiteral("https")), qPrintable(message));
    evaluator.cancel();
}

// Guard for the rule itself: https anywhere, http only to loopback (Ollama).
void TestC4Privacy::endpointUrlRules()
{
    for (const char *ok : {"https://api.openai.com/v1/chat/completions",
                           "http://localhost:11434/api/generate", "http://LOCALHOST:1/x",
                           "http://127.0.0.1:11434/api/generate", "http://[::1]:11434/x"})
        QVERIFY2(LLMEvaluator::endpointUrlError(QString::fromLatin1(ok)).isEmpty(), ok);
    for (const char *bad : {"http://api.example.com/v1", "http://192.168.1.5:11434/x",
                            "ftp://localhost/x", "localhost:11434", ""})
        QVERIFY2(!LLMEvaluator::endpointUrlError(QString::fromLatin1(bad)).isEmpty(), bad);
}

// Bug 2: a modified 0600 file. Its recovery copy and its draft are 0600 in
// 0700 directories; directories and files left wider are tightened.
void TestC4Privacy::draftsAndRecoveryArePrivate()
{
    regression::TempDir tmp;
    const QString secret = tmp.filePath(QStringLiteral("secret.env"));
    QVERIFY(regression::writeBytes(secret, "TOKEN=abc\n"));
    ::chmod(QFile::encodeName(secret).constData(), 0600);
    const QString recoveryDir = dataDir() + QStringLiteral("/recovery");
    const QString recovery = recoveryDir + QLatin1Char('/')
        + QString::fromLatin1(QCryptographicHash::hash(secret.toUtf8(), QCryptographicHash::Md5).toHex())
        + QStringLiteral(".recovery");
    makeWideDir(dataDir());
    makeWideDir(recoveryDir);
    makeWideDir(FileUtils::unsavedCacheBase());
    makeWideFile(recovery, QByteArray(4096, 's'));  // longer than the new copy

    MainWindow window;
    Editor *editor = window.openFile(secret);
    QVERIFY(editor);
    editor->setFocus();
    typeText(editor, QStringLiteral("X"));
    QVERIFY(editor->document()->isModified());

    editor->document()->saveRecovery();
    COMPARE_MODE(recovery, 0600);
    QCOMPARE(regression::readBytes(recovery), editor->document()->text().toUtf8());
    COMPARE_MODE(recoveryDir, 0700);
    QVERIFY(Session::instance().saveUnsavedDocuments(&window));
    const QDir drafts(FileUtils::unsavedCacheBase());
    const QStringList names = drafts.entryList(QDir::Files);
    QVERIFY(!names.isEmpty());
    for (const QString &name : names)
        COMPARE_MODE(drafts.filePath(name), 0600);
    COMPARE_MODE(drafts.path(), 0700);
    COMPARE_MODE(QFileInfo(drafts.path()).absolutePath(), 0700);  // sessions/
    COMPARE_MODE(secret, 0600);
    editor->document()->clearRecovery();
    Session::instance().clearUnsavedCache();
}

// Bug 2: settings.json, session.json and a named session are 0600 in 0700
// directories, also when an earlier version left them 0664 / 0775.
void TestC4Privacy::settingsAndSessionFilesArePrivate()
{
    makeWideDir(configDir());
    makeWideDir(dataDir());
    makeWideDir(dataDir() + QStringLiteral("/sessions"));
    const QString settingsFile = configDir() + QStringLiteral("/settings.json");
    const QString sessionFile = dataDir() + QStringLiteral("/session.json");
    makeWideFile(settingsFile, "{}");
    makeWideFile(sessionFile, "{}");

    Settings::instance().save();
    COMPARE_MODE(settingsFile, 0600);
    COMPARE_MODE(configDir(), 0700);

    MainWindow window;
    Session::instance().save(&window);
    COMPARE_MODE(sessionFile, 0600);
    COMPARE_MODE(dataDir(), 0700);
    Session::instance().saveSession(QStringLiteral("c4"), &window);
    COMPARE_MODE(dataDir() + QStringLiteral("/sessions/c4.json"), 0600);
    COMPARE_MODE(dataDir() + QStringLiteral("/sessions"), 0700);
    Session::instance().deleteSession(QStringLiteral("c4"));
}

// Gate round 1, m2: main.cpp's ensureDirectories() at a real start. A
// profile 1.1.3 left at 0775 / 0664 is tightened before the window opens.
// The build-tree binary runs offscreen in a scratch profile, then is killed.
void TestC4Privacy::startupTightensProfile()
{
    const QString bin = qEnvironmentVariable("PRIMEEDIT_BIN");
    if (bin.isEmpty())
        QSKIP("PRIMEEDIT_BIN is not set (run through ctest)");
    regression::TempDir tmp;
    const QString config = tmp.filePath(QStringLiteral("config"));
    const QString data = tmp.filePath(QStringLiteral("data"));
    // A short runtime dir: one under TMPDIR passes the 108-byte socket limit,
    // and the binary would fall back to /tmp/prime-edit-<uid>, where the
    // SIGKILL below leaves its socket (gate M1). Removed at the end.
    QTemporaryDir runtime(QStringLiteral("/tmp/pe-rt-XXXXXX"));
    QVERIFY(runtime.isValid());
    const QString run = runtime.path();
    for (const QString &dir : {config + "/PrimeEdit/PrimeEdit", data + "/PrimeEdit/PrimeEdit/recovery",
                               data + "/PrimeEdit/PrimeEdit/sessions"})
        QDir().mkpath(dir);
    for (const QString &dir : {config + "/PrimeEdit", config + "/PrimeEdit/PrimeEdit", data + "/PrimeEdit",
                               data + "/PrimeEdit/PrimeEdit", data + "/PrimeEdit/PrimeEdit/recovery",
                               data + "/PrimeEdit/PrimeEdit/sessions"})
        ::chmod(QFile::encodeName(dir).constData(), 0775);
    const QString conf = config + QStringLiteral("/PrimeEdit/PrimeEdit.conf");
    makeWideFile(conf, "[General]\n");
    QDir().mkpath(run);
    ::chmod(QFile::encodeName(run).constData(), 0700);

    QProcess app;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("HOME"), tmp.path());
    env.insert(QStringLiteral("XDG_CONFIG_HOME"), config);
    env.insert(QStringLiteral("XDG_DATA_HOME"), data);
    env.insert(QStringLiteral("XDG_RUNTIME_DIR"), run);
    env.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));
    app.setProcessEnvironment(env);
    app.start(bin, {});
    QVERIFY(app.waitForStarted(10000));
    QTRY_VERIFY_WITH_TIMEOUT(modeOf(conf) == 0600, 15000);
    app.kill();
    app.waitForFinished(5000);

    COMPARE_MODE(config + "/PrimeEdit", 0700);
    COMPARE_MODE(config + "/PrimeEdit/PrimeEdit", 0700);
    COMPARE_MODE(data + "/PrimeEdit", 0700);
    COMPARE_MODE(data + "/PrimeEdit/PrimeEdit", 0700);
    COMPARE_MODE(data + "/PrimeEdit/PrimeEdit/recovery", 0700);
    COMPARE_MODE(data + "/PrimeEdit/PrimeEdit/sessions", 0700);
}

// Bug 3: ranges are autoSaveInterval 5 s - 1 h, fontSize 6-72, tabWidth 1-16
// (the Preferences dialog's spin box ranges). Zero or negative is the default.
void TestC4Privacy::numericSettingsAreClamped_data()
{
    QTest::addColumn<int>("written");   // the same number for all three keys
    QTest::addColumn<int>("interval");
    QTest::addColumn<int>("fontSize");
    QTest::addColumn<int>("tabWidth");
    QTest::newRow("zero") << 0 << 30000 << 10 << 4;
    QTest::newRow("negative") << -40 << 30000 << 10 << 4;
    QTest::newRow("too small") << 1 << 5000 << 6 << 1;
    QTest::newRow("too large") << 999999999 << 3600000 << 72 << 16;
}

void TestC4Privacy::numericSettingsAreClamped()
{
    QFETCH(int, written);
    QDir().mkpath(configDir());
    const QString path = configDir() + QStringLiteral("/settings.json");
    const QByteArray json = QStringLiteral(
        "{\"editor\": {\"autoSaveInterval\": %1, \"fontSize\": %1, \"tabWidth\": %1}}")
        .arg(written).toUtf8();
    QVERIFY(regression::writeBytes(path, json));
    Settings &settings = Settings::instance();
    settings.load();
    const int interval = settings.autoSaveInterval();
    const int fontSize = settings.fontSize();
    const int tabWidth = settings.tabWidth();
    settings.reset();
    QFile::remove(path);
    QTEST(interval, "interval");
    QTEST(fontSize, "fontSize");
    QTEST(tabWidth, "tabWidth");
}

void TestC4Privacy::numericSettersAreClamped()
{
    Settings &settings = Settings::instance();
    settings.setAutoSaveInterval(0);
    settings.setFontSize(-40);
    settings.setTabWidth(0);
    const int interval = settings.autoSaveInterval();
    const int fontSize = settings.fontSize();
    const int tabWidth = settings.tabWidth();
    settings.reset();
    QCOMPARE(interval, 30000);
    QCOMPARE(fontSize, 10);
    QCOMPARE(tabWidth, 4);
}

// Bug 4: a disabled plugin is listed, but none of its code runs.
void TestC4Privacy::disabledPluginCodeNeverRuns()
{
    regression::TempDir tmp;
    const ProbePlugin probe(tmp.path(), tmp.path());
    PluginManager &manager = PluginManager::instance();
    manager.setPluginEnabled(QStringLiteral("C4Probe"), false);
    manager.loadPlugin(probe.path);
    const QByteArray runs = probe.runs();
    const bool listed = manager.hasPlugin(QStringLiteral("C4Probe"));
    manager.unloadAllPlugins();
    manager.setPluginEnabled(QStringLiteral("C4Probe"), true);
    QVERIFY2(runs.isNull(), runs.constData());
    QVERIFY2(listed, "the disabled plugin is still listed for the Plugins dialog");
}

// Bug 4: a second loadPlugins() pass (main.cpp after MainWindow) loads
// nothing again and reports no "already loaded" error.
void TestC4Privacy::pluginsLoadOnce()
{
    regression::TempDir tmp;
    const ProbePlugin probe(tmp.path(), tmp.path());
    PluginManager &manager = PluginManager::instance();
    manager.addPluginDirectory(tmp.path());
    QSignalSpy errors(&manager, &PluginManager::pluginError);
    manager.loadPlugins();
    manager.loadPlugins();
    const QByteArray runs = probe.runs();
    manager.unloadAllPlugins();
    QCOMPARE(errors.count(), 0);
    QCOMPARE(runs, QByteArray("constructed\ninitialized\n"));
}

// Bug 4: plugins in a world-writable directory are not loaded.
void TestC4Privacy::unsafePluginDirectoryIsSkipped()
{
    regression::TempDir tmp;
    regression::TempDir markers;
    const ProbePlugin probe(tmp.path(), markers.path());
    QVERIFY(::chmod(QFile::encodeName(tmp.path()).constData(), 0777) == 0);
    PluginManager &manager = PluginManager::instance();
    manager.addPluginDirectory(tmp.path());
    manager.loadPlugins();
    const QByteArray runs = probe.runs();
    const bool loaded = manager.hasPlugin(QStringLiteral("C4Probe"));
    manager.unloadAllPlugins();
    QVERIFY2(runs.isNull(), runs.constData());
    QVERIFY(!loaded);
}

namespace {

// The name the Plugins dialog lists a file's entry under, or empty.
QString listedName(const QString &filePath)
{
    for (const PluginManager::PluginEntry &e : PluginManager::instance().allEntries()) {
        if (e.filePath == filePath)
            return e.name;
    }
    return QString();
}

void clearPluginStates()
{
    QSettings settings;
    settings.remove(QStringLiteral("Plugins"));
}

} // namespace

// Gate round 1, M1: a plugin whose metadata has no "name" (id from the file
// name, runtime name "C4Trap"). Each "start" is a fresh load after unloading
// everything. Disabled, it runs no code; enabled again from the dialog's
// listing, it loads on the next start; and it is listed under one name.
void TestC4Privacy::unnamedPluginCanBeReenabled()
{
    clearPluginStates();
    regression::TempDir tmp;
    const ProbePlugin probe(tmp.path(), tmp.path(), QStringLiteral(C4_TRAP_PLUGIN));
    PluginManager &manager = PluginManager::instance();

    manager.loadPlugin(probe.path);                        // start 1
    QVERIFY(manager.plugin(QStringLiteral("C4Trap")));
    const QString name1 = listedName(probe.path);
    manager.setPluginEnabled(name1, false);
    manager.unloadAllPlugins();
    QFile::remove(probe.marker);

    manager.loadPlugin(probe.path);                        // start 2
    const QByteArray disabledRuns = probe.runs();
    const QString name2 = listedName(probe.path);
    manager.setPluginEnabled(name2, true);
    manager.unloadAllPlugins();

    manager.loadPlugin(probe.path);                        // start 3
    const bool loaded = manager.plugin(QStringLiteral("C4Trap")) != nullptr;
    const QString name3 = listedName(probe.path);
    manager.unloadAllPlugins();
    clearPluginStates();
    QVERIFY2(disabledRuns.isNull(), disabledRuns.constData());
    QVERIFY2(loaded, "the re-enabled plugin did not load on the next start");
    QCOMPARE(name2, name1);
    QCOMPARE(name3, name1);
}

// Bug 5: a request with no answer ends in a clear error after the timeout
// (60 s in the app; shortened here through setRequestTimeout).
void TestC4Privacy::evaluationTimesOut()
{
    SilentServer server;
    QVERIFY(server.server.isListening());
    LLMEvaluator evaluator;
    QVERIFY2(QMetaObject::invokeMethod(&evaluator, "setRequestTimeout", Q_ARG(int, 300)),
             "LLMEvaluator has no request timeout");
    QSignalSpy errors(&evaluator, &LLMEvaluator::errorOccurred);
    EvalEndpoint endpoint;
    endpoint.url = server.url();
    evaluator.evaluate(QStringLiteral("text"), endpoint);
    QVERIFY2(errors.wait(5000), "no error from an endpoint that never answers");
    const QString message = errors.first().first().toString();
    QVERIFY2(message.contains(QStringLiteral("did not answer")), qPrintable(message));
}

// Gate round 1, m4: a local model (Ollama, stream:false) can take minutes
// to answer, so loopback endpoints wait 5 minutes; remote ones 60 seconds.
void TestC4Privacy::localModelsGetLongerTimeout()
{
    LLMEvaluator evaluator;
    const auto timeoutFor = [&evaluator](const char *url) {
        int ms = -1;
        QMetaObject::invokeMethod(&evaluator, "requestTimeoutFor", Q_RETURN_ARG(int, ms),
                                  Q_ARG(QString, QString::fromLatin1(url)));
        return ms;
    };
    QCOMPARE(timeoutFor("http://localhost:11434/api/generate"), 300000);
    QCOMPARE(timeoutFor("http://127.0.0.1:11434/api/generate"), 300000);
    QCOMPARE(timeoutFor("https://api.openai.com/v1/chat/completions"), 60000);
}

// Bug 5: the first evaluation for an endpoint asks first and names the host;
// No sends nothing, Yes sends and is remembered for that endpoint.
void TestC4Privacy::evaluationAsksOncePerEndpoint()
{
    QSettings().remove(QStringLiteral("Evaluation"));
    SilentServer server;
    QVERIFY(server.server.isListening());
    EvalEndpoint endpoint;
    endpoint.url = server.url();
    LLMEvaluator::saveEndpoint(endpoint);
    regression::TempDir tmp;
    QVERIFY(regression::writeBytes(tmp.filePath(QStringLiteral("a.txt")), "alpha beta"));
    MainWindow window;
    Editor *editor = window.openFile(tmp.filePath(QStringLiteral("a.txt")));
    QVERIFY(editor);
    selectRange(editor, 0, 5);

    {
        MessageBoxAnswerer no(QMessageBox::No);
        QVERIFY(QMetaObject::invokeMethod(&window, "evaluateSelection", Qt::DirectConnection));
        QCOMPARE(no.seen.size(), 1);
        QVERIFY2(no.seen.first().contains(QStringLiteral("127.0.0.1")), qPrintable(no.seen.first()));
    }
    QVERIFY2(!server.requested(500), "the selection was sent although the user said No");
    {
        MessageBoxAnswerer yes(QMessageBox::Yes);
        QVERIFY(QMetaObject::invokeMethod(&window, "evaluateSelection", Qt::DirectConnection));
        QCOMPARE(yes.seen.size(), 1);
    }
    QVERIFY(server.requested(3000));
    {
        MessageBoxAnswerer watcher(QMessageBox::No);
        QVERIFY(QMetaObject::invokeMethod(&window, "evaluateSelection", Qt::DirectConnection));
        QCOMPARE(watcher.seen.size(), 0);
    }
    QVERIFY(server.requested(3000));
    QFile::remove(endpointPath());
    QSettings().remove(QStringLiteral("Evaluation"));
}

PRIMEEDIT_REGRESSION_MAIN(TestC4Privacy)
#include "test_c4_privacy.moc"
