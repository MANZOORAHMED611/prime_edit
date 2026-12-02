// Retire the write-only recovery files (spec
// docs/superpowers/specs/2026-12-01-retire-recovery-files.md, section 5).
// 1.1.5 wrote <AppData>/recovery/<md5(path) or uuid>.recovery every
// autoSaveInterval ms for every modified document, and nothing ever read them
// back: the drafts (sessions/unsaved) are the store that session restore uses.
// After the change no recovery file is written, the directory is not created,
// and files an older version left there are neither read, changed nor deleted
// (Q1 option A), though an existing directory is still tightened to 0700 (C4).
#include "support.h"

#include "core/document.h"
#include "core/session.h"
#include "editor_driver.h"
#include "ui/editor.h"
#include "ui/mainwindow.h"
#include "ui/tabwidget.h"
#include "utils/settings.h"

#include <QAbstractButton>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>

#include <sys/stat.h>
#include <utime.h>

namespace {

const QString kScratchMarker = QStringLiteral("/home-test_retire_recovery");
// 2020-01-01T00:00:00Z: an mtime no write during the test can produce.
constexpr qint64 kOldMtime = 1577836800;

QString dataDir() { return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation); }
QString recoveryDir() { return dataDir() + QStringLiteral("/recovery"); }
QString settingsPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation)
        + QStringLiteral("/settings.json");
}

int modeOf(const QString &path)
{
    struct stat st;
    if (::stat(QFile::encodeName(path).constData(), &st) != 0)
        return -1;
    return static_cast<int>(st.st_mode & 07777);
}

QString recoveryListing()
{
    return QDir(recoveryDir()).entryList(QDir::Files).join(QLatin1Char(','));
}

// The name 1.1.5 gave the recovery file of a titled document.
QString recoveryNameFor(const QString &path)
{
    return QString::fromLatin1(QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Md5).toHex())
        + QStringLiteral(".recovery");
}

// A file with known bytes and an old mtime, as an older version left it.
bool writeOldFile(const QString &path, const QByteArray &bytes)
{
    if (!regression::writeBytes(path, bytes))
        return false;
    const struct utimbuf times{static_cast<time_t>(kOldMtime), static_cast<time_t>(kOldMtime)};
    return ::utime(QFile::encodeName(path).constData(), &times) == 0;
}

#define VERIFY_UNTOUCHED(path, bytes) \
    do { \
        QCOMPARE(regression::readBytes(path), QByteArray(bytes)); \
        QCOMPARE(QFileInfo(path).lastModified().toSecsSinceEpoch(), kOldMtime); \
    } while (0)

void typeInto(Editor *editor, const QString &text)
{
    QVERIFY(editor);
    editor->setFocus();
    typeText(editor, text);
    QVERIFY(editor->document()->isModified());
}

Editor *editorForFile(MainWindow &window, const QString &path)
{
    for (Editor *editor : window.allEditors()) {
        if (editor->document() && editor->document()->filePath() == path)
            return editor;
    }
    return nullptr;
}

Editor *editorWithText(MainWindow &window, const QString &text)
{
    for (Editor *editor : window.allEditors()) {
        if (editor->rawText() == text)
            return editor;
    }
    return nullptr;
}

// Clicks `answer` on every message box that opens while it is alive.
struct PromptAnswerer {
    QMessageBox::StandardButton answer;
    int answered = 0;
    QTimer timer;

    explicit PromptAnswerer(QMessageBox::StandardButton button) : answer(button)
    {
        QObject::connect(&timer, &QTimer::timeout, [this]() {
            auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            if (!box || !box->button(answer))
                return;
            ++answered;
            box->button(answer)->click();
        });
        timer.start(20);
    }
};

// A scratch profile for one real launch of the build-tree binary (as in
// test_c4_privacy startupTightensProfile). The runtime dir is short, under
// /tmp: one under TMPDIR passes the 108-byte socket limit and the binary
// would fall back to /tmp/prime-edit-<uid>, where SIGKILL leaves its socket.
struct LaunchProfile {
    regression::TempDir tmp;
    QTemporaryDir runtime{QStringLiteral("/tmp/pe-rt-XXXXXX")};
    QString config = tmp.filePath(QStringLiteral("config"));
    QString data = tmp.filePath(QStringLiteral("data"));
    QString appData = data + QStringLiteral("/PrimeEdit/PrimeEdit");
    QString conf = config + QStringLiteral("/PrimeEdit/PrimeEdit.conf");

    // The app tightens PrimeEdit.conf to 0600 in ensureDirectories(), after
    // the data directories: a 0664 conf turning 0600 proves that step ran.
    bool prepare()
    {
        QDir().mkpath(config + QStringLiteral("/PrimeEdit"));
        if (!regression::writeBytes(conf, "[General]\n"))
            return false;
        ::chmod(QFile::encodeName(conf).constData(), 0664);
        return runtime.isValid();
    }

    // Starts the binary, waits until ensureDirectories() ran, then kills it.
    bool launchOnce(const QString &bin)
    {
        QProcess app;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("HOME"), tmp.path());
        env.insert(QStringLiteral("XDG_CONFIG_HOME"), config);
        env.insert(QStringLiteral("XDG_DATA_HOME"), data);
        env.insert(QStringLiteral("XDG_RUNTIME_DIR"), runtime.path());
        env.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));
        app.setProcessEnvironment(env);
        app.start(bin, {});
        if (!app.waitForStarted(10000))
            return false;
        QElapsedTimer clock;
        clock.start();
        while (modeOf(conf) != 0600 && clock.elapsed() < 15000)
            QTest::qWait(20);
        app.kill();
        app.waitForFinished(5000);
        return modeOf(conf) == 0600;
    }
};

} // namespace

class TestRetireRecovery : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void init();
    void cleanup();
    void noRecoveryFileIsWritten();
    void startupCreatesNoRecoveryDirectory();
    void oldRecoveryFilesAreLeftAlone();
    void draftsStillRoundTrip();
    void oldAutoSaveKeysLoadAndDropOut();
};

void TestRetireRecovery::initTestCase()
{
    for (const char *name : {"HOME", "XDG_DATA_HOME", "XDG_CONFIG_HOME"}) {
        const QString value = qEnvironmentVariable(name);
        QVERIFY2(value.contains(kScratchMarker), qPrintable(QString("%1=%2").arg(name, value)));
    }
    QVERIFY2(recoveryDir().contains(kScratchMarker), qPrintable(recoveryDir()));
}

// Each case starts with no recovery directory and no drafts in the scratch
// profile (initTestCase proved it is the ctest scratch HOME, never the user's).
void TestRetireRecovery::init()
{
    QDir(recoveryDir()).removeRecursively();
    Session::instance().clearUnsavedCache();
}

void TestRetireRecovery::cleanup()
{
    Settings::instance().reset();
    QFile::remove(settingsPath());
    QDir(recoveryDir()).removeRecursively();
    Session::instance().clearUnsavedCache();
}

// T1: a modified titled tab and a modified untitled tab, with the interval at
// its 5 s floor. 1.1.5 wrote two .recovery files within one interval.
void TestRetireRecovery::noRecoveryFileIsWritten()
{
    QDir().mkpath(QFileInfo(settingsPath()).absolutePath());
    QVERIFY(regression::writeBytes(settingsPath(), "{\"editor\": {\"autoSaveInterval\": 5000}}"));
    Settings::instance().load();  // the MainWindow constructor reads the interval
    regression::TempDir tmp;
    const QString path = tmp.filePath(QStringLiteral("titled.txt"));
    QVERIFY(regression::writeBytes(path, "titled\n"));

    MainWindow window;
    typeInto(window.openFile(path), QStringLiteral("A"));
    window.newFile();
    typeInto(window.currentEditor(), QStringLiteral("untitled"));

    QElapsedTimer clock;
    clock.start();
    QTRY_VERIFY_WITH_TIMEOUT(QDir(recoveryDir()).exists() || clock.elapsed() > 7000, 10000);
    QVERIFY2(!QDir(recoveryDir()).exists(),
             qPrintable(QStringLiteral("recovery/ holds: ") + recoveryListing()));
}

// T2: a real start creates sessions/ but not recovery/; a recovery/ an older
// version left at 0775 is tightened to 0700 and its file is not touched (R3).
void TestRetireRecovery::startupCreatesNoRecoveryDirectory()
{
    const QString bin = qEnvironmentVariable("PRIMEEDIT_BIN");
    if (bin.isEmpty())
        QSKIP("PRIMEEDIT_BIN is not set (run through ctest)");
    LaunchProfile profile;
    QVERIFY(profile.prepare());
    QVERIFY2(profile.launchOnce(bin), "ensureDirectories() did not run");
    QVERIFY(QFileInfo(profile.appData + QStringLiteral("/sessions")).isDir());
    QVERIFY2(!QFileInfo::exists(profile.appData + QStringLiteral("/recovery")),
             "startup created recovery/");

    const QString old = profile.appData + QStringLiteral("/recovery");
    const QString leftover = old + QStringLiteral("/left-by-1.1.5.recovery");
    QVERIFY(QDir().mkpath(old));
    ::chmod(QFile::encodeName(old).constData(), 0775);
    QVERIFY(writeOldFile(leftover, "old user text"));
    ::chmod(QFile::encodeName(leftover).constData(), 0600);
    ::chmod(QFile::encodeName(profile.conf).constData(), 0664);
    QVERIFY2(profile.launchOnce(bin), "ensureDirectories() did not run");
    QCOMPARE(modeOf(old), 0700);
    QCOMPARE(QDir(old).entryList(QDir::Files), QStringList{QStringLiteral("left-by-1.1.5.recovery")});
    VERIFY_UNTOUCHED(leftover, "old user text");
    QCOMPARE(modeOf(leftover), 0600);
}

// T3: files an older version left are not read, changed or deleted, also
// the ones named for open tabs: 1.1.5 deleted A's on save and B's on close.
void TestRetireRecovery::oldRecoveryFilesAreLeftAlone()
{
    regression::TempDir tmp;
    const QString pathA = QFileInfo(tmp.path()).canonicalFilePath() + QStringLiteral("/a.txt");
    const QString pathB = QFileInfo(tmp.path()).canonicalFilePath() + QStringLiteral("/b.txt");
    QVERIFY(regression::writeBytes(pathA, "alpha\n"));
    QVERIFY(regression::writeBytes(pathB, "beta\n"));
    QVERIFY(QDir().mkpath(recoveryDir()));
    const QString fileA = recoveryDir() + QLatin1Char('/') + recoveryNameFor(pathA);
    const QString fileB = recoveryDir() + QLatin1Char('/') + recoveryNameFor(pathB);
    const QString other = recoveryDir() + QStringLiteral("/0123456789abcdef.recovery");
    QVERIFY(writeOldFile(fileA, "stale A"));
    QVERIFY(writeOldFile(fileB, "stale B"));
    QVERIFY(writeOldFile(other, "stale other"));

    {
        MainWindow window;
        Editor *editorA = window.openFile(pathA);
        Editor *editorB = window.openFile(pathB);
        QVERIFY(editorA && editorB);
        QCOMPARE(editorA->document()->filePath(), pathA);  // the hashed path
        typeInto(editorB, QStringLiteral("B"));
        typeInto(editorA, QStringLiteral("A"));
        window.setCurrentTabIndex(window.tabWidget()->indexOf(editorA));
        window.saveFile();
        QVERIFY(!editorA->document()->isModified());
        PromptAnswerer discard(QMessageBox::Discard);
        QVERIFY(window.closeFile(window.tabWidget()->indexOf(editorB)));
        QCOMPARE(discard.answered, 1);
        QVERIFY(window.close());
    }
    VERIFY_UNTOUCHED(fileA, "stale A");
    VERIFY_UNTOUCHED(fileB, "stale B");
    VERIFY_UNTOUCHED(other, "stale other");
}

// T4 (guard): drafts of a modified titled and a modified untitled tab come
// back after quit and relaunch, and no recovery directory appears.
void TestRetireRecovery::draftsStillRoundTrip()
{
    regression::TempDir tmp;
    const QString path = tmp.filePath(QStringLiteral("titled.txt"));
    QVERIFY(regression::writeBytes(path, "titled\n"));
    QString titledText;
    {
        MainWindow window;
        Editor *titled = window.openFile(path);
        typeInto(titled, QStringLiteral("T"));
        titledText = titled->rawText();
        window.newFile();
        typeInto(window.currentEditor(), QStringLiteral("untitled draft"));
        QVERIFY(window.close());
    }
    QVERIFY(!QFileInfo::exists(recoveryDir()));

    MainWindow window;
    Session::instance().restoreDrafts(&window);
    Editor *titled = editorForFile(window, path);
    QVERIFY2(titled, "the titled draft did not restore");
    QCOMPARE(titled->rawText(), titledText);
    QVERIFY2(editorWithText(window, QStringLiteral("untitled draft")), "the untitled draft did not restore");
    QVERIFY(!QFileInfo::exists(recoveryDir()));
}

// T5: a settings.json written by 1.1.5 still loads; the auto-save keys are
// ignored and drop out at the next save.
void TestRetireRecovery::oldAutoSaveKeysLoadAndDropOut()
{
    QDir().mkpath(QFileInfo(settingsPath()).absolutePath());
    QVERIFY(regression::writeBytes(
        settingsPath(), "{\"editor\": {\"autoSave\": true, \"autoSaveInterval\": 0, \"fontSize\": 14}}"));
    Settings &settings = Settings::instance();
    settings.load();
    QCOMPARE(settings.fontSize(), 14);

    settings.save();
    const QJsonDocument saved = QJsonDocument::fromJson(regression::readBytes(settingsPath()));
    QVERIFY(saved.isObject());
    const QJsonObject editor = saved.object().value(QStringLiteral("editor")).toObject();
    QCOMPARE(editor.value(QStringLiteral("fontSize")).toInt(), 14);
    QVERIFY2(!editor.contains(QStringLiteral("autoSave")), "editor.autoSave is still written");
    QVERIFY2(!editor.contains(QStringLiteral("autoSaveInterval")), "editor.autoSaveInterval is still written");
}

PRIMEEDIT_REGRESSION_MAIN(TestRetireRecovery)
#include "test_retire_recovery.moc"
