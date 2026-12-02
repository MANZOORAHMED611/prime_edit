// Restore safety (spec docs/superpowers/specs/2026-12-02-restore-safety-remote-and-feff.md).
// R1: the startup sweep of a crashed session's remote copies ran after the
//     restore, so it deleted (synced) or moved (unsynced) the very copy a
//     restored tab had just opened, and Save then failed. The sweep now runs
//     first; the restored draft goes to an untitled tab instead.
// R2: Qt 6.2.4's QJsonDocument::fromJson drops one raw U+FEFF at the start of
//     a string with no escape in it, so a draft starting with U+FEFF lost it.
//     The draft writer escapes it as \ufeff and the reader escapes raw ones.
//
// Every remote store here lives in the suite's own TMPDIR (ctest sets it per
// suite); initTestCase refuses to run anywhere else.
#include "support.h"

#include "core/document.h"
#include "core/documentmanager.h"
#include "core/remoteconnection.h"
#include "core/remotefilestore.h"
#include "core/session.h"
#include "ui/editor.h"
#include "ui/mainwindow.h"
#include "ui/notificationbar.h"
#include "utils/fileutils.h"

#include <QDirIterator>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QRandomGenerator>
#include <QStandardPaths>

#include <fcntl.h>
#include <sys/file.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {

const QChar kFeff(0xFEFF);
const QString kSuiteMarker = QStringLiteral("/home-test_restore_safety/");

QString cacheDir()
{
    return FileUtils::unsavedCacheBase();
}

QString corruptDir()
{
    return cacheDir() + QStringLiteral(".corrupt");
}

void resetCache()
{
    for (const QString &suffix : {"", ".new", ".old", "_tmp", ".corrupt"})
        QDir(cacheDir() + suffix).removeRecursively();
    QDir().mkpath(cacheDir());
}

QJsonObject draftEntry(const QString &text, const QString &original)
{
    return QJsonObject{{"text", text}, {"originalFilePath", original},
                       {"encoding", "UTF-8"}, {"title", "draft"}};
}

// Written the way 1.1.6 writes a draft: QJsonDocument::toJson, nothing else.
bool writeDraft(const QString &name, const QByteArray &bytes)
{
    return regression::writeBytes(cacheDir() + QLatin1Char('/') + name, bytes);
}

QString storeDirOf(const QString &copy)
{
    return QFileInfo(QFileInfo(copy).absolutePath()).absolutePath();
}

// A crashed session's store: a child process creates a RemoteFileStore and one
// copy, then _exit()s without running destructors, so its .owner lock is
// released and its directory left behind. Returns the copy's path.
QString crashedSessionCopy(bool unsynced)
{
    const QString handoff = QDir::tempPath() + QStringLiteral("/copy-path");
    QFile::remove(handoff);
    const pid_t pid = ::fork();
    if (pid == 0) {
        auto *store = new RemoteFileStore();  // never destroyed: the crash
        const QString path = store->newLocalPath(QStringLiteral("/srv/app/config.txt"));
        bool ok = !path.isEmpty() && regression::writeBytes(path, "remote text\n");
        if (ok && unsynced)
            store->setUnsynced(path, QStringLiteral("bob@h port 22: /srv/app/config.txt"));
        ok = ok && regression::writeBytes(handoff, path.toUtf8());
        ::_exit(ok ? 0 : 1);
    }
    int status = 0;
    if (pid < 0 || ::waitpid(pid, &status, 0) != pid || !WIFEXITED(status)
        || WEXITSTATUS(status) != 0)
        return QString();
    return QString::fromUtf8(regression::readBytes(handoff));
}

QStringList tabsUnder(MainWindow &window, const QString &dir)
{
    QStringList paths;
    for (Editor *e : window.allEditors()) {
        const QString path = e->document() ? e->document()->filePath() : QString();
        if (path.startsWith(dir + QLatin1Char('/')))
            paths << path;
    }
    return paths;
}

Editor *editorWithText(MainWindow &window, const QString &text)
{
    for (Editor *e : window.allEditors()) {
        if (e->rawText() == text)
            return e;
    }
    return nullptr;
}

QString notice(MainWindow &window)
{
    QString shown;
    for (QLabel *label : window.findChild<NotificationBar*>()->findChildren<QLabel*>())
        shown += label->text();
    return shown;
}

QStringList keptCopies(const QString &name)
{
    QStringList found;
    QDirIterator it(RemoteFileStore::keptRoot(), {name}, QDir::Files | QDir::Hidden,
                    QDirIterator::Subdirectories);
    while (it.hasNext())
        found << it.next();
    return found;
}

QStringList storeDirs()
{
    return QDir(QDir::tempPath()).entryList({QStringLiteral("prime-edit-remote-*")},
                                            QDir::Dirs | QDir::Hidden);
}

// True when some live process (here: a store in this one) holds dir's .owner.
bool ownerIsLocked(const QString &dir)
{
    const int fd = ::open(QFile::encodeName(dir + QStringLiteral("/.owner")).constData(), O_RDONLY);
    if (fd < 0)
        return false;
    const bool locked = ::flock(fd, LOCK_EX | LOCK_NB) != 0;
    ::close(fd);
    return locked;
}

// A fake `ssh` first on PATH that runs the remote command locally (no host is
// ever contacted). Restores PATH when it goes out of scope.
class FakeSsh
{
public:
    explicit FakeSsh(const QString &bin) : m_oldPath(qgetenv("PATH"))
    {
        const QByteArray body = "#!/bin/sh\n"
                                "while [ $# -gt 0 ] && [ \"$1\" != \"--\" ]; do shift; done\n"
                                "shift 2\n"
                                "exec sh -c \"$*\"\n";
        const QString ssh = bin + QStringLiteral("/ssh");
        m_ok = QDir().mkpath(bin) && regression::writeBytes(ssh, body)
               && QFile::setPermissions(ssh, QFileDevice::ReadOwner | QFileDevice::ExeOwner);
        qputenv("PATH", QFile::encodeName(bin) + ':' + m_oldPath);
    }
    ~FakeSsh() { qputenv("PATH", m_oldPath); }
    bool isValid() const { return m_ok; }

private:
    QByteArray m_oldPath;
    bool m_ok = false;
};

// Opens remotePath as the Open Remote dialog does; waits for its tab.
Editor *openRemote(MainWindow &window, const QString &remotePath)
{
    RemoteConnection::ConnectionInfo info;
    info.name = QStringLiteral("fake");
    info.host = QStringLiteral("fakehost.invalid");
    info.username = QStringLiteral("bob");
    info.authMethod = QStringLiteral("key");
    if (!QMetaObject::invokeMethod(&window, "onRemoteFileSelected", Qt::DirectConnection,
                                   Q_ARG(RemoteConnection::ConnectionInfo, info),
                                   Q_ARG(QString, remotePath)))
        return nullptr;
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 10000) {
        for (Editor *e : window.allEditors()) {
            if (e->document() && e->document()->filePath().endsWith(QFileInfo(remotePath).fileName()))
                return e;
        }
        QTest::qWait(20);
    }
    return nullptr;
}

// Writes text as an untitled draft from one window and restores it into a
// fresh one. Returns the hex UTF-8 of every restored editor's text.
QStringList draftRoundTrip(const QString &text)
{
    Session::instance().clearUnsavedCache();
    {
        MainWindow window;
        Editor *editor = window.currentEditor();
        if (!editor)
            return {};
        editor->setPlainText(text);
        if (!Session::instance().saveUnsavedDocuments(&window))
            return {};
    }
    MainWindow window;
    Session::instance().restoreDrafts(&window);
    QStringList texts;
    for (Editor *editor : window.allEditors())
        texts << QString::fromLatin1(editor->rawText().toUtf8().toHex());
    return texts;
}

QStringList restoredTexts()
{
    MainWindow window;
    Session::instance().restoreDrafts(&window);
    QStringList texts;
    for (Editor *editor : window.allEditors())
        texts << editor->rawText();
    return texts;
}

QString randomJsonString(QRandomGenerator &rng)
{
    static const QStringList pieces = {
        QString(kFeff), QString(QChar(0xFFFE)), QString(QChar(0)), QString(QChar(0x2028)),
        QString::fromUcs4(U"\U0001F600"), QStringLiteral("\""), QStringLiteral("\\"),
        QStringLiteral("a"), QStringLiteral("\n"), QString(QChar(0xE9))};
    QString s;
    const int length = int(rng.bounded(9));
    for (int i = 0; i < length; ++i)
        s += pieces.at(int(rng.bounded(pieces.size())));
    return s;
}

} // namespace

class TestRestoreSafety : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void init();
    void cleanup();

    void remoteLeftoverIsNotUnderARestoredTab();     // T1
    void liveStoreIsUntouched();                     // T2
    void unsyncedLeftoverIsKeptAndReported();        // T3
    void draftRoundTripKeepsFeff_data();             // T4 (b)-(e)
    void draftRoundTripKeepsFeff();
    void oldRawDraftIsRecovered();                   // T5 (a)
    void draftWithFileBomIsRestored();               // T5 (b)
    void feffEscapeIsLosslessAndValid();             // T6
    void truncatedDraftStillGoesToCorrupt();         // T6

private:
    regression::TempDir m_fixture;
};

void TestRestoreSafety::initTestCase()
{
    // Never the developer's /tmp: every store this suite makes or sweeps is in
    // the TMPDIR ctest gives the suite.
    QVERIFY2(QDir::tempPath().contains(kSuiteMarker), qPrintable(QDir::tempPath()));
    QVERIFY(m_fixture.isValid());
}

void TestRestoreSafety::init()
{
    resetCache();
    QDir(RemoteFileStore::keptRoot()).removeRecursively();
}

void TestRestoreSafety::cleanup()
{
    DocumentManager::instance().closeAllDocuments();
    resetCache();
}

// T1. Synced copy of a crashed session, with a draft of it.
void TestRestoreSafety::remoteLeftoverIsNotUnderARestoredTab()
{
    const QString copy = crashedSessionCopy(false);
    QVERIFY2(!copy.isEmpty() && QFile::exists(copy), qPrintable(copy));
    const QString store = storeDirOf(copy);
    QVERIFY(writeDraft(QStringLiteral("a.json"),
                       QJsonDocument(draftEntry(QStringLiteral("edited"), copy)).toJson()));

    MainWindow window;
    window.reportRemoteLeftovers(window.restoreStartupState());

    QVERIFY2(tabsUnder(window, store).isEmpty(), qPrintable(tabsUnder(window, store).join(' ')));
    Editor *draft = editorWithText(window, QStringLiteral("edited"));
    QVERIFY2(draft, "the draft text is in no tab");
    QVERIFY(draft->document()->isUntitled());
    QVERIFY2(notice(window).contains(copy), qPrintable(notice(window)));
    QVERIFY(!QFileInfo::exists(store));  // C2: a synced leftover is deleted, as in 1.1.6
}

// T2. C1: a store held by a live session survives startup, and the window's
// own store is created on the first remote open after it.
void TestRestoreSafety::liveStoreIsUntouched()
{
    RemoteFileStore live;
    const QString copy = live.newLocalPath(QStringLiteral("/srv/live.txt"));
    QVERIFY(!copy.isEmpty() && regression::writeBytes(copy, "in use\n"));
    MainWindow window;
    window.reportRemoteLeftovers(window.restoreStartupState());
    QCOMPARE(regression::readBytes(copy), QByteArray("in use\n"));
    QVERIFY(ownerIsLocked(live.path()));

    const QStringList before = storeDirs();
    const FakeSsh ssh(m_fixture.filePath(QStringLiteral("bin")));
    QVERIFY(ssh.isValid());
    const QString remoteFile = m_fixture.filePath(QStringLiteral("opened-later.txt"));
    QVERIFY(regression::writeBytes(remoteFile, "from the host\n"));
    Editor *opened = openRemote(window, remoteFile);
    QVERIFY2(opened, "the remote file did not open");
    const QString windowStore = storeDirOf(opened->document()->filePath());
    QVERIFY2(!before.contains(QFileInfo(windowStore).fileName()), qPrintable(windowStore));
    QVERIFY(ownerIsLocked(windowStore));
    QCOMPARE(regression::readBytes(opened->document()->filePath()), QByteArray("from the host\n"));
}

// T3. Unsynced copy of a crashed session, with a draft of it.
void TestRestoreSafety::unsyncedLeftoverIsKeptAndReported()
{
    const QString copy = crashedSessionCopy(true);
    QVERIFY2(!copy.isEmpty() && QFile::exists(copy), qPrintable(copy));
    const QString store = storeDirOf(copy);
    QVERIFY(writeDraft(QStringLiteral("a.json"),
                       QJsonDocument(draftEntry(QStringLiteral("edited"), copy)).toJson()));

    MainWindow window;
    window.reportRemoteLeftovers(window.restoreStartupState());

    QVERIFY2(tabsUnder(window, store).isEmpty(), qPrintable(tabsUnder(window, store).join(' ')));
    const QStringList kept = keptCopies(QStringLiteral("config.txt"));
    QCOMPARE(kept.size(), 1);
    QCOMPARE(regression::readBytes(kept.first()), QByteArray("remote text\n"));
    QVERIFY2(notice(window).contains(QFileInfo(kept.first()).absolutePath()),
             qPrintable(notice(window)));
    Editor *draft = editorWithText(window, QStringLiteral("edited"));
    QVERIFY2(draft, "the draft text is in no tab");
    QVERIFY(draft->document()->isUntitled());
}

// T4 (b)-(e). (a) is test_a2_leading_feff::draftKeepsLeadingFeff.
void TestRestoreSafety::draftRoundTripKeepsFeff_data()
{
    QTest::addColumn<QString>("text");
    QTest::newRow("two-leading") << QString(kFeff) + QString(kFeff) + QStringLiteral("draft");
    QTest::newRow("mid-text") << QStringLiteral("dr") + QString(kFeff) + QStringLiteral("aft");
    QTest::newRow("at-end") << QStringLiteral("draft") + QString(kFeff);
    QTest::newRow("leading-multi-line") << QString(kFeff) + QStringLiteral("line 1\nline 2");
}

void TestRestoreSafety::draftRoundTripKeepsFeff()
{
    QFETCH(QString, text);
    const QStringList texts = draftRoundTrip(text);
    QVERIFY2(texts.contains(QString::fromLatin1(text.toUtf8().toHex())), qPrintable(texts.join(' ')));
}

// T5 (a). A draft as 1.1.6 wrote it: raw EF BB BF at the start of "text".
void TestRestoreSafety::oldRawDraftIsRecovered()
{
    QVERIFY(writeDraft(QStringLiteral("a.json"),
                       "{\n    \"encoding\": \"UTF-8\",\n    \"originalFilePath\": \"\",\n"
                       "    \"text\": \"\xEF\xBB\xBF" "old draft\",\n    \"title\": \"draft\"\n}\n"));
    const QString expected = QString(kFeff) + QStringLiteral("old draft");
    const QStringList texts = restoredTexts();
    QVERIFY2(texts.contains(expected), qPrintable(texts.join(' ')));
}

// T5 (b). A draft file that starts with a file BOM (an editor may add one).
void TestRestoreSafety::draftWithFileBomIsRestored()
{
    QVERIFY(writeDraft(QStringLiteral("a.json"),
                       "\xEF\xBB\xBF"
                           + QJsonDocument(draftEntry(QStringLiteral("bom file"), QString())).toJson()));
    const QStringList texts = restoredTexts();
    QVERIFY2(texts.contains(QStringLiteral("bom file")), qPrintable(texts.join(' ')));
    QVERIFY(QDir(corruptDir()).entryList(QDir::Files).isEmpty());
}

// T6. The escape round trip over random objects, in both output formats.
void TestRestoreSafety::feffEscapeIsLosslessAndValid()
{
    QRandomGenerator rng(20261202);
    for (int i = 0; i < 400; ++i) {
        QJsonObject obj;
        const int fields = 1 + int(rng.bounded(5));
        for (int f = 0; f < fields; ++f)
            obj.insert(QString::number(f) + randomJsonString(rng), randomJsonString(rng));
        for (const auto format : {QJsonDocument::Indented, QJsonDocument::Compact}) {
            const QByteArray stored = FileUtils::escapeRawFeff(QJsonDocument(obj).toJson(format));
            QVERIFY2(!stored.contains("\xEF\xBB\xBF"), stored.constData());
            QJsonParseError error;
            const QJsonDocument back =
                QJsonDocument::fromJson(FileUtils::prepareJsonForParse(stored), &error);
            QVERIFY2(error.error == QJsonParseError::NoError, qPrintable(error.errorString()));
            QCOMPARE(back.object(), obj);
        }
    }
}

// T6. C4: a draft that does not parse is still moved to corrupt/.
void TestRestoreSafety::truncatedDraftStillGoesToCorrupt()
{
    QVERIFY(writeDraft(QStringLiteral("a.json"), "{\n    \"text\": \"\xEF\xBB\xBF" "abc"));
    restoredTexts();
    QCOMPARE(QDir(corruptDir()).entryList(QDir::Files), QStringList{QStringLiteral("a.json")});
    QVERIFY(!QFile::exists(cacheDir() + QStringLiteral("/a.json")));
}

PRIMEEDIT_REGRESSION_MAIN(TestRestoreSafety)
#include "test_restore_safety.moc"
