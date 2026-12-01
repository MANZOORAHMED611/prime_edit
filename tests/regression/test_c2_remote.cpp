// C2: remote editing (QA on 1.1.1, OpenSSH 8.9).
// 1. Remote paths were shell-quoted into scp's user@host:'path' argument:
//    download failed ("filename does not match request" with the legacy
//    protocol, "No such file" in SFTP mode) and SFTP-mode upload failed.
// 2. A failed upload left the document marked saved and showed only a
//    transient notification. It now stays modified and a persistent error
//    offers Retry; success is reported only after the upload succeeded.
// 3. Remote copies went to $TMPDIR/prime-edit-remote-<basename>: a
//    predictable name (a planted symlink there redirected the download) that
//    was never deleted. They now live in a private 0700 per-session directory,
//    a copy is removed when its tab closes and the directory at exit.
// 4. The directory listing parsed `ls -laF`: a symlink was listed as a file
//    named "link -> target", runs of spaces collapsed, a trailing '*' or '@'
//    was cut from real names, and another date format shifted the name column.
// 5. Only a leading '-' was rejected in host and user: host "h:/etc/" built
//    "bob@h:/etc/" and pointed the transfer at another path.
//
// No real host is ever contacted. A fake `ssh` placed first on PATH logs its
// argv and runs the remote command locally with `sh -c`, the way sshd hands a
// command to the login shell, so the "remote" filesystem is a scratch dir. A
// fake `scp` runs the real /usr/bin/scp over that fake ssh (`scp -S`), so the
// old scp-based transfers are exercised exactly as on a real server.
#include "support.h"

#include "core/document.h"
#include "core/documentmanager.h"
#include "core/remoteconnection.h"
#include "editor_driver.h"
#include "ui/editor.h"
#include "ui/mainwindow.h"
#include "ui/notificationbar.h"
#include "ui/tabwidget.h"

#include <QDirIterator>
#include <QElapsedTimer>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>
#include <QAbstractButton>
#include <QFileInfo>
#include <QLabel>
#include <QProcess>
#include <QMessageBox>
#include <QSet>
#include <QSignalSpy>

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {

const char *const kFakeSsh = R"SH(#!/bin/sh
# Fake ssh for tests: never connects anywhere.
{ printf 'ARGV'; for a in "$@"; do printf ' [%s]' "$a"; done; printf '\n'; } >> "$FAKE_SSH_LOG"
if [ -e "$FAKE_SSH_FAIL" ]; then echo "fake ssh: connection refused" >&2; exit 255; fi
subsystem=0
while [ $# -gt 0 ]; do
  case "$1" in
    --) shift; break ;;
    -s) subsystem=1; shift ;;
    -[BbcDEeFIiJLlmOoPpQRSWw]) shift 2 ;;
    -*) shift ;;
    *) break ;;
  esac
done
shift  # the host
cd "$FAKE_REMOTE_HOME" || exit 1  # sshd starts the command in the home dir
if [ "$subsystem" = 1 ]; then exec /usr/lib/openssh/sftp-server; fi
exec sh -c "$*"
)SH";

// The private directories between a remote copy and $TMPDIR, innermost first.
QStringList dirsBetween(const QString &file, const QString &tmpRoot)
{
    QStringList dirs;
    QString dir = QFileInfo(file).absolutePath();
    while (dir.startsWith(tmpRoot + QLatin1Char('/'))) {
        dirs << dir;
        dir = QFileInfo(dir).absolutePath();
    }
    return dirs;
}

mode_t modeOf(const QString &path)
{
    struct stat st {};
    if (::lstat(QFile::encodeName(path).constData(), &st) != 0)
        return mode_t(-1);
    return st.st_mode & 07777;
}

// The visible message box with a button whose text contains label, or null.
QAbstractButton *visibleBoxButton(const QString &label)
{
    for (QWidget *w : QApplication::topLevelWidgets()) {
        auto *box = qobject_cast<QMessageBox*>(w);
        if (!box || !box->isVisible())
            continue;
        for (QAbstractButton *b : box->buttons()) {
            if (b->text().remove(QLatin1Char('&')).contains(label, Qt::CaseInsensitive))
                return b;
        }
    }
    return nullptr;
}

bool writeExecutable(const QString &path, const QByteArray &body);

// Answers every QMessageBox that becomes visible while it is alive (modal ones
// too, from inside their exec loop): clicks the first button whose text holds
// one of labels, in order of preference. Records each box's text.
class BoxAnswerer
{
public:
    explicit BoxAnswerer(const QStringList &labels) : m_labels(labels)
    {
        QObject::connect(&m_timer, &QTimer::timeout, [this]() { answer(); });
        m_timer.start(20);
    }
    QStringList texts() const { return m_texts; }

private:
    void answer()
    {
        for (QWidget *w : QApplication::topLevelWidgets()) {
            auto *box = qobject_cast<QMessageBox*>(w);
            if (!box || !box->isVisible() || box->property("answered").toBool())
                continue;
            for (const QString &label : m_labels) {
                for (QAbstractButton *b : box->buttons()) {
                    if (b->text().remove(QLatin1Char('&')).contains(label, Qt::CaseInsensitive)) {
                        box->setProperty("answered", true);
                        m_texts << box->text();
                        b->click();
                        return;
                    }
                }
            }
        }
    }

    QTimer m_timer;
    QStringList m_labels;
    QStringList m_texts;
};

// The application data dir (QStandardPaths test mode, inside the suite's HOME).
QString appDataDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
}

// Files named name anywhere under the application data dir.
QStringList keptCopies(const QString &name)
{
    QStringList found;
    QDirIterator it(appDataDir(), {name}, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext())
        found << it.next();
    return found;
}

// Prepends a directory holding a remote-side `cat` to PATH for one test. The
// upload form (`cat` with no arguments) sleeps SLOW_SECS while SLOW_FLAG
// exists (consumed once), then fails if FAIL_AFTER_FLAG exists. Restores PATH.
class SlowRemoteCat
{
public:
    explicit SlowRemoteCat(const QString &dir) : m_oldPath(qgetenv("PATH"))
    {
        const QByteArray body =
            "#!/bin/sh\n"
            "if [ $# -eq 0 ]; then\n"
            "  if [ -e \"$SLOW_FLAG\" ]; then mv \"$SLOW_FLAG\" \"$SLOW_FLAG.used\"; "
            "sleep \"${SLOW_SECS:-2}\"; fi\n"
            "  if [ -e \"$FAIL_AFTER_FLAG\" ]; then echo 'fake: link dropped' >&2; exit 1; fi\n"
            "fi\n"
            "exec /bin/cat \"$@\"\n";
        m_ok = QDir().mkpath(dir) && writeExecutable(dir + QStringLiteral("/cat"), body);
        qputenv("PATH", QFile::encodeName(dir) + ':' + m_oldPath);
        m_slowFlag = dir + QStringLiteral("/slow");
        m_failFlag = dir + QStringLiteral("/fail-after");
        qputenv("SLOW_FLAG", QFile::encodeName(m_slowFlag));
        qputenv("FAIL_AFTER_FLAG", QFile::encodeName(m_failFlag));
    }
    ~SlowRemoteCat()
    {
        qputenv("PATH", m_oldPath);
        qunsetenv("SLOW_FLAG");
        qunsetenv("FAIL_AFTER_FLAG");
    }
    bool isValid() const { return m_ok; }
    bool slowNextUpload() const { return regression::writeBytes(m_slowFlag, ""); }
    bool failUploads(bool fail) const
    {
        return fail ? regression::writeBytes(m_failFlag, "") : (QFile::remove(m_failFlag), true);
    }

private:
    QByteArray m_oldPath;
    QString m_slowFlag;
    QString m_failFlag;
    bool m_ok = false;
};

bool writeExecutable(const QString &path, const QByteArray &body)
{
    if (!regression::writeBytes(path, body))
        return false;
    return QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                           | QFileDevice::ExeOwner);
}

} // namespace

class TestC2Remote : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void init();
    void cleanup();

    // Bug 1
    void downloadKeepsPathBytesExact_data();
    void downloadKeepsPathBytesExact();
    void uploadKeepsPathBytesExact_data();
    void uploadKeepsPathBytesExact();
    void failedDownloadLeavesNoLocalFile();

    // Bug 2
    void failedUploadKeepsDocumentModifiedAndOffersRetry();
    void successfulUploadLeavesDocumentSaved();
    void savesDuringAnUploadAreUploadedInOrder();
    void quitAfterFailedUploadKeepsTheCopy();
    void quitDuringUploadWaitsForIt();
    void destroyedWindowKeepsUnsyncedCopy();
    void startupRecoversLeftoversOfACrashedSession();
    void quitKeepsDotNamedCopies_data();
    void quitKeepsDotNamedCopies();
    void destroyedWindowKeepsDotNamedCopy();
    void launchedBinarySweepsOnlyTheSuiteTmpdir();
    void sweepSkipsALockedSessionWhosePidLooksDead();

    // Bug 3
    void remoteCopyLivesInPrivateDirectory();
    void closingTabRemovesUnmodifiedCopy();
    void closingWindowRemovesCopyDirectory();

    // Bug 4
    void listingKeepsNamesAndShowsLinks_data();
    void listingKeepsNamesAndShowsLinks();
    void listingOfMissingDirectoryFails();

    // Bug 5
    void invalidHostUserOrPortIsRejected_data();
    void invalidHostUserOrPortIsRejected();
    void validHostsAreAccepted_data();
    void validHostsAreAccepted();

private:
    RemoteConnection::ConnectionInfo info() const;
    QString tmpRoot() const { return m_fixture.filePath(QStringLiteral("tmp")); }
    Editor *openRemote(MainWindow &mw, const QString &remotePath, const QSet<QString> &known = {});
    QString remote(const QString &name) const { return m_remoteRoot + QLatin1Char('/') + name; }
    QByteArray sshLog() const { return regression::readBytes(m_logPath); }
    void addSpecialPaths();

    regression::TempDir m_fixture;
    QString m_remoteRoot;
    QString m_localRoot;
    QString m_logPath;
    QString m_failFlag;
    QString m_pwnedMarker;
    // TMPDIR exactly as ctest set it, before initTestCase points it elsewhere
    const QString m_ctestTmpdir = QString::fromLocal8Bit(qgetenv("TMPDIR"));
};

void TestC2Remote::initTestCase()
{
    QVERIFY(m_fixture.isValid());
    const QString bin = m_fixture.filePath(QStringLiteral("bin"));
    m_remoteRoot = m_fixture.filePath(QStringLiteral("remote"));
    m_localRoot = m_fixture.filePath(QStringLiteral("local"));
    QVERIFY(QDir().mkpath(bin) && QDir().mkpath(m_remoteRoot) && QDir().mkpath(m_localRoot));
    QVERIFY(QDir().mkpath(m_fixture.filePath(QStringLiteral("tmp"))));
    m_logPath = m_fixture.filePath(QStringLiteral("ssh.log"));
    m_failFlag = m_fixture.filePath(QStringLiteral("fail-ssh"));
    m_pwnedMarker = m_fixture.filePath(QStringLiteral("PWNED"));

    QVERIFY(writeExecutable(bin + QStringLiteral("/ssh"), kFakeSsh));
    const QByteArray scp = "#!/bin/sh\nexec /usr/bin/scp $FAKE_SCP_MODE -S '" + QFile::encodeName(bin)
                           + "/ssh' \"$@\"\n";
    QVERIFY(writeExecutable(bin + QStringLiteral("/scp"), scp));
    qputenv("PATH", QFile::encodeName(bin) + ':' + qgetenv("PATH"));
    qputenv("FAKE_SSH_LOG", QFile::encodeName(m_logPath));
    qputenv("FAKE_SSH_FAIL", QFile::encodeName(m_failFlag));
    qputenv("FAKE_REMOTE_HOME", QFile::encodeName(m_fixture.path()));
    qputenv("TMPDIR", QFile::encodeName(m_fixture.filePath(QStringLiteral("tmp"))));
}

void TestC2Remote::init()
{
    QFile::remove(m_logPath);
    QFile::remove(m_failFlag);
    QFile::remove(m_pwnedMarker);
    // Copies kept by an earlier run (the suite's HOME persists in the build tree)
    QDir(appDataDir() + QStringLiteral("/unsynced-remote-copies")).removeRecursively();
}

void TestC2Remote::cleanup()
{
    DocumentManager::instance().closeAllDocuments();
}

// Opens remotePath the way the Open Remote dialog does and waits for its tab:
// the editor whose file name ends with the remote basename and is not in known.
Editor *TestC2Remote::openRemote(MainWindow &mw, const QString &remotePath,
                                 const QSet<QString> &known)
{
    const bool invoked = QMetaObject::invokeMethod(
        &mw, "onRemoteFileSelected", Qt::DirectConnection,
        Q_ARG(RemoteConnection::ConnectionInfo, info()), Q_ARG(QString, remotePath));
    if (!invoked)
        return nullptr;
    const QString suffix = QFileInfo(remotePath).fileName();
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 10000) {
        for (Editor *e : mw.allEditors()) {
            const QString path = e->document() ? e->document()->filePath() : QString();
            if (path.endsWith(suffix) && !known.contains(path))
                return e;
        }
        QTest::qWait(20);
    }
    return nullptr;
}

RemoteConnection::ConnectionInfo TestC2Remote::info() const
{
    RemoteConnection::ConnectionInfo ci;
    ci.name = QStringLiteral("fake");
    ci.host = QStringLiteral("fakehost.invalid");
    ci.username = QStringLiteral("bob");
    ci.authMethod = QStringLiteral("key");
    return ci;
}

// Names that break when quoted for the wrong side: spaces, quotes, `$`, a
// command substitution that would create PWNED in the fake remote home, a
// leading dash, glob and shell metacharacters. Each runs with scp in legacy
// mode (-O, the OpenSSH 8.x default) and SFTP mode (-s, the 9.0+ default).
void TestC2Remote::addSpecialPaths()
{
    QTest::addColumn<QString>("scpMode");
    QTest::addColumn<QString>("name");
    QTest::newRow("legacy/plain") << QStringLiteral("-O") << QStringLiteral("r.txt");
    QTest::newRow("sftp/plain") << QStringLiteral("-s") << QStringLiteral("r.txt");
    QTest::newRow("legacy/spaces") << QStringLiteral("-O") << QStringLiteral("with  two spaces.txt");
    QTest::newRow("sftp/spaces") << QStringLiteral("-s") << QStringLiteral("with  two spaces.txt");
    QTest::newRow("legacy/single-quote") << QStringLiteral("-O") << QStringLiteral("it's.txt");
    QTest::newRow("sftp/single-quote") << QStringLiteral("-s") << QStringLiteral("it's.txt");
    QTest::newRow("legacy/double-quote") << QStringLiteral("-O") << QStringLiteral("say \"hi\".txt");
    QTest::newRow("sftp/double-quote") << QStringLiteral("-s") << QStringLiteral("say \"hi\".txt");
    QTest::newRow("legacy/dollar") << QStringLiteral("-O") << QStringLiteral("cost $HOME.txt");
    QTest::newRow("sftp/dollar") << QStringLiteral("-s") << QStringLiteral("cost $HOME.txt");
    QTest::newRow("legacy/subst") << QStringLiteral("-O") << QStringLiteral("x $(touch PWNED).txt");
    QTest::newRow("sftp/subst") << QStringLiteral("-s") << QStringLiteral("x $(touch PWNED).txt");
    QTest::newRow("legacy/backtick") << QStringLiteral("-O") << QStringLiteral("x `touch PWNED`.txt");
    QTest::newRow("sftp/backtick") << QStringLiteral("-s") << QStringLiteral("x `touch PWNED`.txt");
    QTest::newRow("legacy/leading-dash") << QStringLiteral("-O") << QStringLiteral("-rf.txt");
    QTest::newRow("sftp/leading-dash") << QStringLiteral("-s") << QStringLiteral("-rf.txt");
    QTest::newRow("legacy/metachars") << QStringLiteral("-O") << QStringLiteral("a;b&c|d>e<f*?[x].txt");
    QTest::newRow("sftp/metachars") << QStringLiteral("-s") << QStringLiteral("a;b&c|d>e<f*?[x].txt");
}

void TestC2Remote::downloadKeepsPathBytesExact_data() { addSpecialPaths(); }

void TestC2Remote::downloadKeepsPathBytesExact()
{
    QFETCH(QString, scpMode);
    QFETCH(QString, name);
    qputenv("FAKE_SCP_MODE", scpMode.toLatin1());
    const QByteArray content = "remote content of " + name.toUtf8() + "\n\x01\xff binary";
    QVERIFY(regression::writeBytes(remote(name), content));
    const QString local = m_localRoot + QStringLiteral("/download.bin");
    QFile::remove(local);

    RemoteConnection conn;
    conn.setConnectionInfo(info());
    QSignalSpy done(&conn, &RemoteConnection::fileDownloaded);
    QSignalSpy failed(&conn, &RemoteConnection::connectionError);
    conn.downloadFile(remote(name), local);
    QTRY_VERIFY_WITH_TIMEOUT(done.count() + failed.count() > 0, 10000);
    QVERIFY2(failed.isEmpty(), qPrintable(failed.value(0).value(0).toString()));
    QCOMPARE(regression::readBytes(local), content);
    QVERIFY(!QFile::exists(m_pwnedMarker));
}

void TestC2Remote::uploadKeepsPathBytesExact_data() { addSpecialPaths(); }

void TestC2Remote::uploadKeepsPathBytesExact()
{
    QFETCH(QString, scpMode);
    QFETCH(QString, name);
    qputenv("FAKE_SCP_MODE", scpMode.toLatin1());
    QVERIFY(regression::writeBytes(remote(name), "old content\n"));
    const QString local = m_localRoot + QStringLiteral("/upload.bin");
    const QByteArray content = "new content for " + name.toUtf8() + "\n\x02\xfe";
    QVERIFY(regression::writeBytes(local, content));

    RemoteConnection conn;
    conn.setConnectionInfo(info());
    QSignalSpy done(&conn, &RemoteConnection::fileUploaded);
    QSignalSpy failed(&conn, &RemoteConnection::connectionError);
    conn.uploadFile(local, remote(name));
    QTRY_VERIFY_WITH_TIMEOUT(done.count() + failed.count() > 0, 10000);
    QVERIFY2(failed.isEmpty(), qPrintable(failed.value(0).value(0).toString()));
    QCOMPARE(regression::readBytes(remote(name)), content);
    QVERIFY(!QFile::exists(m_pwnedMarker));
}

void TestC2Remote::failedDownloadLeavesNoLocalFile()
{
    const QString local = m_localRoot + QStringLiteral("/missing.bin");
    QFile::remove(local);
    RemoteConnection conn;
    conn.setConnectionInfo(info());
    QSignalSpy done(&conn, &RemoteConnection::fileDownloaded);
    QSignalSpy failed(&conn, &RemoteConnection::connectionError);
    conn.downloadFile(remote(QStringLiteral("does-not-exist.txt")), local);
    QTRY_VERIFY_WITH_TIMEOUT(done.count() + failed.count() > 0, 10000);
    QCOMPARE(done.count(), 0);
    QCOMPARE(failed.count(), 1);
    QVERIFY(!QFile::exists(local));
}

void TestC2Remote::failedUploadKeepsDocumentModifiedAndOffersRetry()
{
    QVERIFY(regression::writeBytes(remote(QStringLiteral("save.txt")), "old\n"));
    MainWindow mw;
    Editor *e = openRemote(mw, remote(QStringLiteral("save.txt")));
    QVERIFY(e);
    Document *doc = e->document();
    typeText(e, QStringLiteral("X"));
    QVERIFY(doc->isModified() || contentModified(e));

    QVERIFY(regression::writeBytes(m_failFlag, ""));
    QFile::remove(m_logPath);
    mw.saveFile();
    QTRY_VERIFY_WITH_TIMEOUT(sshLog().contains("cat >"), 10000);
    QTest::qWait(300);  // the upload's result reaches the window
    QVERIFY2(doc->isModified(), "a failed upload must leave the document modified");
    QTRY_VERIFY_WITH_TIMEOUT(visibleBoxButton(QStringLiteral("Retry")) != nullptr, 3000);
    QCOMPARE(regression::readBytes(remote(QStringLiteral("save.txt"))), QByteArray("old\n"));

    // Retry once the connection works again: uploaded, and only then saved.
    QFile::remove(m_failFlag);
    visibleBoxButton(QStringLiteral("Retry"))->click();
    QTRY_COMPARE_WITH_TIMEOUT(regression::readBytes(remote(QStringLiteral("save.txt"))),
                              QByteArray("Xold\n"), 10000);
    QTRY_VERIFY_WITH_TIMEOUT(!doc->isModified(), 3000);
    QVERIFY(!visibleBoxButton(QStringLiteral("Retry")));
}

void TestC2Remote::successfulUploadLeavesDocumentSaved()
{
    QVERIFY(regression::writeBytes(remote(QStringLiteral("ok-save.txt")), "old\n"));
    MainWindow mw;
    Editor *e = openRemote(mw, remote(QStringLiteral("ok-save.txt")));
    QVERIFY(e);
    typeText(e, QStringLiteral("Y"));
    mw.saveFile();
    QTRY_COMPARE_WITH_TIMEOUT(regression::readBytes(remote(QStringLiteral("ok-save.txt"))),
                              QByteArray("Yold\n"), 10000);
    QTest::qWait(200);
    QVERIFY(!e->document()->isModified());
    QVERIFY(!visibleBoxButton(QStringLiteral("Retry")));
}

// Gate F2: a save while an upload runs must not start a second, overlapping
// `cat >`: the slower, older upload would finish last and leave stale bytes.
// The document reads modified until the last upload has succeeded.
void TestC2Remote::savesDuringAnUploadAreUploadedInOrder()
{
    SlowRemoteCat slow(m_fixture.filePath(QStringLiteral("slowbin-f2")));
    QVERIFY(slow.isValid());
    QVERIFY(regression::writeBytes(remote(QStringLiteral("race.txt")), "old\n"));
    MainWindow mw;
    Editor *e = openRemote(mw, remote(QStringLiteral("race.txt")));
    QVERIFY(e);
    Document *doc = e->document();
    typeText(e, QStringLiteral("FIRST-SAVE-LONGER-TEXT "));
    QVERIFY(slow.slowNextUpload());
    mw.saveFile();  // upload 1: takes 2 s
    QTest::qWait(300);
    const bool modifiedWhileUploading = doc->isModified();
    typeText(e, QStringLiteral("2"));
    mw.saveFile();  // a second save while upload 1 runs

    const QByteArray expected("FIRST-SAVE-LONGER-TEXT 2old\n");
    QTRY_VERIFY_WITH_TIMEOUT(!doc->isModified(), 10000);
    QTest::qWait(2500);  // anything still writing to the host has finished now
    QCOMPARE(regression::readBytes(remote(QStringLiteral("race.txt"))), expected);
    QCOMPARE(regression::readBytes(doc->filePath()), expected);
    QVERIFY2(modifiedWhileUploading, "the document must read modified while its upload runs");
    QVERIFY(!doc->isModified());
}

// Gate F1a: failed upload, tab closed, error dismissed, quit. The host never
// got the edit, so the local copy must survive at a lasting path the user is
// told about.
void TestC2Remote::quitAfterFailedUploadKeepsTheCopy()
{
    QVERIFY(regression::writeBytes(remote(QStringLiteral("lost.txt")), "host copy\n"));
    QStringList texts;
    {
        MainWindow mw;
        Editor *e = openRemote(mw, remote(QStringLiteral("lost.txt")));
        QVERIFY(e);
        typeText(e, QStringLiteral("X"));
        QVERIFY(regression::writeBytes(m_failFlag, ""));
        mw.saveFile();
        QTRY_VERIFY_WITH_TIMEOUT(visibleBoxButton(QStringLiteral("Retry")) != nullptr, 10000);
        visibleBoxButton(QStringLiteral("Close"))->click();
        {
            BoxAnswerer discard({QStringLiteral("Discard"), QStringLiteral("Don't Save")});
            QVERIFY(mw.closeFile(mw.tabWidget()->indexOf(e)));
        }
        BoxAnswerer quit({QStringLiteral("Keep"), QStringLiteral("OK")});
        mw.close();
        texts = quit.texts();
    }
    QCOMPARE(regression::readBytes(remote(QStringLiteral("lost.txt"))), QByteArray("host copy\n"));
    const QStringList kept = keptCopies(QStringLiteral("lost.txt"));
    QCOMPARE(kept.size(), 1);
    QCOMPARE(regression::readBytes(kept.first()), QByteArray("Xhost copy\n"));
    QVERIFY2(texts.join(QLatin1Char('\n')).contains(QFileInfo(kept.first()).absolutePath()),
             qPrintable(texts.join(QLatin1Char('\n'))));
}

// Gate F1b: quit while an upload runs. Quit waits for it, so the host gets the
// saved text and nothing is left to keep.
void TestC2Remote::quitDuringUploadWaitsForIt()
{
    SlowRemoteCat slow(m_fixture.filePath(QStringLiteral("slowbin-f1b")));
    QVERIFY(slow.isValid());
    QVERIFY(regression::writeBytes(remote(QStringLiteral("quit.txt")), "precious original\n"));
    {
        MainWindow mw;
        Editor *e = openRemote(mw, remote(QStringLiteral("quit.txt")));
        QVERIFY(e);
        typeText(e, QStringLiteral("NEW WORK "));
        QVERIFY(slow.slowNextUpload());
        mw.saveFile();
        QTest::qWait(500);  // the upload is running
        BoxAnswerer answerer({QStringLiteral("Keep"), QStringLiteral("OK")});
        mw.close();
        // close() returns only once the upload has landed, before the window
        // (and the ssh it owns) is destroyed.
        QCOMPARE(regression::readBytes(remote(QStringLiteral("quit.txt"))),
                 QByteArray("NEW WORK precious original\n"));
        QVERIFY(answerer.texts().isEmpty());
    }
    QTest::qWait(2500);  // nothing still running may change the host afterwards
    QCOMPARE(regression::readBytes(remote(QStringLiteral("quit.txt"))),
             QByteArray("NEW WORK precious original\n"));
    QCOMPARE(keptCopies(QStringLiteral("quit.txt")), QStringList());
}

// The window is destroyed without closeEvent (no prompt can run): a copy the
// host does not have is still never deleted.
void TestC2Remote::destroyedWindowKeepsUnsyncedCopy()
{
    QVERIFY(regression::writeBytes(remote(QStringLiteral("gone.txt")), "host\n"));
    {
        MainWindow mw;
        Editor *e = openRemote(mw, remote(QStringLiteral("gone.txt")));
        QVERIFY(e);
        typeText(e, QStringLiteral("Y"));
        QVERIFY(regression::writeBytes(m_failFlag, ""));
        mw.saveFile();
        QTRY_VERIFY_WITH_TIMEOUT(visibleBoxButton(QStringLiteral("Retry")) != nullptr, 10000);
    }
    const QStringList kept = keptCopies(QStringLiteral("gone.txt"));
    QCOMPARE(kept.size(), 1);
    QCOMPARE(regression::readBytes(kept.first()), QByteArray("Yhost\n"));
}

// A pid that was just used by a process that has exited.
qint64 deadPid()
{
    QProcess p;
    p.start(QStringLiteral("/bin/true"), {});
    if (!p.waitForStarted())
        return -1;
    const qint64 pid = p.processId();
    p.waitForFinished();
    return pid;
}

// Writes a session directory as a crashed (or live) PrimeEdit leaves it.
bool makeSessionDir(const QString &root, qint64 ownerPid,
                    const QList<QPair<QString, QByteArray>> &copies, const QStringList &unsynced)
{
    if (::mkdir(QFile::encodeName(root).constData(), 0700) != 0
        || !regression::writeBytes(root + QStringLiteral("/.owner"), QByteArray::number(ownerPid)))
        return false;
    for (int i = 0; i < copies.size(); ++i) {
        const QString sub = root + QLatin1Char('/') + QString::number(i + 1);
        if (::mkdir(QFile::encodeName(sub).constData(), 0700) != 0
            || !regression::writeBytes(sub + QLatin1Char('/') + copies[i].first, copies[i].second))
            return false;
        // <n>.unsynced beside the numbered dir: the copy's name, then its target
        if (unsynced.contains(copies[i].first)
            && !regression::writeBytes(sub + QStringLiteral(".unsynced"),
                                       copies[i].first.toUtf8() + "\nbob@h port 22: /x\n"))
            return false;
    }
    return true;
}

// Holds an exclusive flock on a session's .owner, as its live editor does.
class OwnerLock
{
public:
    explicit OwnerLock(const QString &sessionDir)
        : m_fd(::open(QFile::encodeName(sessionDir + QStringLiteral("/.owner")).constData(), O_RDONLY))
    {
        m_locked = m_fd >= 0 && ::flock(m_fd, LOCK_EX | LOCK_NB) == 0;
    }
    ~OwnerLock()
    {
        if (m_fd >= 0)
            ::close(m_fd);
    }
    bool isLocked() const { return m_locked; }

private:
    int m_fd = -1;
    bool m_locked = false;
};

// Gate F7: a crash leaves the 0700 session dir behind. At startup, a dead
// session's unsynced copies are kept (and the user told), its synced copies
// and empty dirs deleted; a live session's dir is left alone.
void TestC2Remote::startupRecoversLeftoversOfACrashedSession()
{
    const qint64 dead = deadPid();
    QVERIFY(dead > 0);
    const QString deadA = tmpRoot() + QStringLiteral("/prime-edit-remote-deadA1");
    const QString deadB = tmpRoot() + QStringLiteral("/prime-edit-remote-deadB2");
    const QString live = tmpRoot() + QStringLiteral("/prime-edit-remote-liveC3");
    for (const QString &d : {deadA, deadB, live})
        QDir(d).removeRecursively();
    QVERIFY(makeSessionDir(deadA, dead, {{QStringLiteral("a.txt"), "unsynced edit\n"},
                                         {QStringLiteral("b.txt"), "synced\n"},
                                         {QStringLiteral(".env"), "SECRET=1\n"}},
                           {QStringLiteral("a.txt"), QStringLiteral(".env")}));
    QVERIFY(makeSessionDir(deadB, dead, {{QStringLiteral("c.txt"), "synced\n"}}, {}));
    QVERIFY(makeSessionDir(live, ::getpid(), {{QStringLiteral("d.txt"), "in use\n"}},
                           {QStringLiteral("d.txt")}));
    const OwnerLock liveLock(live);
    QVERIFY(liveLock.isLocked());

    MainWindow mw;
    QVERIFY(QMetaObject::invokeMethod(&mw, "recoverRemoteLeftovers", Qt::DirectConnection));

    const QStringList kept = keptCopies(QStringLiteral("a.txt"));
    QCOMPARE(kept.size(), 1);
    QCOMPARE(regression::readBytes(kept.first()), QByteArray("unsynced edit\n"));
    const QStringList keptEnv = keptCopies(QStringLiteral(".env"));  // R2-1: hidden names too
    QCOMPARE(keptEnv.size(), 1);
    QCOMPARE(regression::readBytes(keptEnv.first()), QByteArray("SECRET=1\n"));
    QVERIFY(!QFileInfo::exists(deadA));
    QVERIFY(!QFileInfo::exists(deadB));
    QCOMPARE(regression::readBytes(live + QStringLiteral("/1/d.txt")), QByteArray("in use\n"));
    QVERIFY(QFile::exists(live + QStringLiteral("/1.unsynced")));
    QString shown;
    for (QLabel *label : mw.findChild<NotificationBar*>()->findChildren<QLabel*>())
        shown += label->text();
    QVERIFY2(shown.contains(QFileInfo(kept.first()).absolutePath()), qPrintable(shown));
    QDir(live).removeRecursively();
}

// Gate round 2 hardening: an editor in another PID namespace (flatpak, snap,
// a container sharing /tmp) records a pid that looks dead here. Liveness is
// the flock its editor holds on .owner, not the pid.
void TestC2Remote::sweepSkipsALockedSessionWhosePidLooksDead()
{
    const QString dir = tmpRoot() + QStringLiteral("/prime-edit-remote-nsE5");
    QDir(dir).removeRecursively();
    QVERIFY(makeSessionDir(dir, deadPid(), {{QStringLiteral("e.txt"), "elsewhere\n"}},
                           {QStringLiteral("e.txt")}));
    MainWindow mw;
    {
        const OwnerLock lock(dir);
        QVERIFY(lock.isLocked());
        QVERIFY(QMetaObject::invokeMethod(&mw, "recoverRemoteLeftovers", Qt::DirectConnection));
        QCOMPARE(regression::readBytes(dir + QStringLiteral("/1/e.txt")), QByteArray("elsewhere\n"));
        QCOMPARE(keptCopies(QStringLiteral("e.txt")), QStringList());
    }
    // Once that editor is gone (lock released), the session is recovered.
    QVERIFY(QMetaObject::invokeMethod(&mw, "recoverRemoteLeftovers", Qt::DirectConnection));
    QCOMPARE(keptCopies(QStringLiteral("e.txt")).size(), 1);
    QVERIFY(!QFileInfo::exists(dir));
}

// Gate R2-1: a copy of a hidden remote file (.env, .bashrc) was not found by
// the keep step, so it was neither kept nor reported. Names equal to the
// store's own bookkeeping files must not collide with them either.
void TestC2Remote::quitKeepsDotNamedCopies_data()
{
    QTest::addColumn<QString>("name");
    QTest::newRow("env") << QStringLiteral(".env");
    QTest::newRow("named-like-marker") << QStringLiteral(".unsynced");
    QTest::newRow("named-like-owner") << QStringLiteral(".owner");
}

void TestC2Remote::quitKeepsDotNamedCopies()
{
    QFETCH(QString, name);
    QVERIFY(regression::writeBytes(remote(name), "KEY=old\n"));
    QStringList texts;
    {
        MainWindow mw;
        Editor *e = openRemote(mw, remote(name));
        QVERIFY(e);
        typeText(e, QStringLiteral("X"));
        QVERIFY(regression::writeBytes(m_failFlag, ""));
        mw.saveFile();
        QTRY_VERIFY_WITH_TIMEOUT(visibleBoxButton(QStringLiteral("Retry")) != nullptr, 10000);
        visibleBoxButton(QStringLiteral("Close"))->click();
        BoxAnswerer quit({QStringLiteral("Keep"), QStringLiteral("OK")});
        mw.close();
        texts = quit.texts();
    }
    const QStringList kept = keptCopies(name);
    QCOMPARE(kept.size(), 1);
    QCOMPARE(regression::readBytes(kept.first()), QByteArray("XKEY=old\n"));
    QVERIFY2(texts.join(QLatin1Char('\n')).contains(kept.first()),
             qPrintable(texts.join(QLatin1Char('\n'))));
}

void TestC2Remote::destroyedWindowKeepsDotNamedCopy()
{
    QVERIFY(regression::writeBytes(remote(QStringLiteral(".bashrc")), "alias a=b\n"));
    {
        MainWindow mw;
        Editor *e = openRemote(mw, remote(QStringLiteral(".bashrc")));
        QVERIFY(e);
        typeText(e, QStringLiteral("#"));
        QVERIFY(regression::writeBytes(m_failFlag, ""));
        mw.saveFile();
        QTRY_VERIFY_WITH_TIMEOUT(visibleBoxButton(QStringLiteral("Retry")) != nullptr, 10000);
    }
    const QStringList kept = keptCopies(QStringLiteral(".bashrc"));
    QCOMPARE(kept.size(), 1);
    QCOMPARE(regression::readBytes(kept.first()), QByteArray("#alias a=b\n"));
}

// Gate R2-2: suites that launch the real binary must give it a private
// TMPDIR, or its startup sweep runs against the developer's /tmp. ctest sets
// TMPDIR=<suite home>/tmp (0700); the binary launched with the suite's
// environment sweeps a dead session planted there.
void TestC2Remote::launchedBinarySweepsOnlyTheSuiteTmpdir()
{
    const QString home = QDir::homePath();
    QVERIFY2(!m_ctestTmpdir.isEmpty() && m_ctestTmpdir.startsWith(home + QLatin1Char('/')),
             qPrintable(QStringLiteral("TMPDIR=[%1] HOME=[%2]").arg(m_ctestTmpdir, home)));
    QCOMPARE(modeOf(m_ctestTmpdir), mode_t(0700));
    const QString bin = qEnvironmentVariable("PRIMEEDIT_BIN");
    QVERIFY(QFileInfo(bin).isExecutable());

    const qint64 dead = deadPid();
    const QString planted = m_ctestTmpdir + QStringLiteral("/prime-edit-remote-planted");
    QDir(planted).removeRecursively();
    QVERIFY(makeSessionDir(planted, dead, {{QStringLiteral("p.txt"), "planted\n"}}, {}));

    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("TMPDIR"), m_ctestTmpdir);
    // A short runtime dir: ctest's passes the 108-byte socket limit, and the
    // binary would fall back to /tmp/prime-edit-<uid>, where the SIGKILL
    // below leaves its socket (gate M1). Removed at the end of the test.
    QTemporaryDir runtime(QStringLiteral("/tmp/pe-rt-XXXXXX"));
    QVERIFY(runtime.isValid());
    QVERIFY(::chmod(QFile::encodeName(runtime.path()).constData(), 0700) == 0);
    env.insert(QStringLiteral("XDG_RUNTIME_DIR"), runtime.path());
    QProcess app;
    app.setProcessEnvironment(env);
    app.start(bin, {});
    QVERIFY(app.waitForStarted());
    QTRY_VERIFY_WITH_TIMEOUT(!QFileInfo::exists(planted), 20000);
    app.kill();
    app.waitForFinished(5000);
}

// The copy is not at the old predictable name (where a planted symlink would
// redirect the download), every directory above it is private, and two remote
// files with one basename get separate copies.
void TestC2Remote::remoteCopyLivesInPrivateDirectory()
{
    QVERIFY(QDir().mkpath(remote(QStringLiteral("a"))) && QDir().mkpath(remote(QStringLiteral("b"))));
    QVERIFY(regression::writeBytes(remote(QStringLiteral("a/r3.txt")), "from a\n"));
    QVERIFY(regression::writeBytes(remote(QStringLiteral("b/r3.txt")), "from b\n"));
    const QString victim = m_fixture.filePath(QStringLiteral("victim"));
    QVERIFY(regression::writeBytes(victim, "victim\n"));
    const QString predictable = tmpRoot() + QStringLiteral("/prime-edit-remote-r3.txt");
    QFile::remove(predictable);
    QVERIFY(QFile::link(victim, predictable));

    MainWindow mw;
    Editor *a = openRemote(mw, remote(QStringLiteral("a/r3.txt")));
    QVERIFY(a);
    const QString pathA = a->document()->filePath();
    Editor *b = openRemote(mw, remote(QStringLiteral("b/r3.txt")), {pathA});
    QVERIFY(b);
    const QString pathB = b->document()->filePath();

    QCOMPARE(regression::readBytes(victim), QByteArray("victim\n"));
    QVERIFY(pathA != predictable && pathB != predictable && pathA != pathB);
    QCOMPARE(regression::readBytes(pathA), QByteArray("from a\n"));
    QCOMPARE(regression::readBytes(pathB), QByteArray("from b\n"));
    const QStringList dirs = dirsBetween(pathA, tmpRoot());
    QVERIFY2(!dirs.isEmpty(), qPrintable(pathA));
    for (const QString &dir : dirs)
        QVERIFY2(modeOf(dir) == 0700, qPrintable(dir));
    QFile::remove(predictable);
}

void TestC2Remote::closingTabRemovesUnmodifiedCopy()
{
    QVERIFY(regression::writeBytes(remote(QStringLiteral("close.txt")), "close me\n"));
    MainWindow mw;
    Editor *e = openRemote(mw, remote(QStringLiteral("close.txt")));
    QVERIFY(e);
    const QString local = e->document()->filePath();
    QVERIFY(QFile::exists(local));
    const int index = mw.tabWidget()->indexOf(e);
    QVERIFY(index >= 0);
    QVERIFY(mw.closeFile(index));
    QTRY_VERIFY_WITH_TIMEOUT(!QFile::exists(local), 5000);
    QCOMPARE(regression::readBytes(remote(QStringLiteral("close.txt"))), QByteArray("close me\n"));
}

void TestC2Remote::closingWindowRemovesCopyDirectory()
{
    QVERIFY(regression::writeBytes(remote(QStringLiteral("exit.txt")), "exit\n"));
    QStringList dirs;
    QString local;
    {
        MainWindow mw;
        Editor *e = openRemote(mw, remote(QStringLiteral("exit.txt")));
        QVERIFY(e);
        local = e->document()->filePath();
        dirs = dirsBetween(local, tmpRoot());
    }
    QVERIFY(!QFile::exists(local));
    QVERIFY2(!dirs.isEmpty(), qPrintable(local));
    for (const QString &dir : dirs)
        QVERIFY2(!QFileInfo::exists(dir), qPrintable(dir));
}

void TestC2Remote::listingKeepsNamesAndShowsLinks_data()
{
    QTest::addColumn<QByteArray>("timeStyle");
    QTest::newRow("default-ls-dates") << QByteArray();
    QTest::newRow("long-iso-dates") << QByteArray("long-iso");
}

// Entries are "d:" directory, "f:" file, "l:" symlink to a non-directory (or
// dangling), "L:" symlink to a directory; the name follows byte for byte.
void TestC2Remote::listingKeepsNamesAndShowsLinks()
{
    QFETCH(QByteArray, timeStyle);
    regression::TempDir target;
    const QString dir = m_remoteRoot + QStringLiteral("/listing");
    QDir(dir).removeRecursively();
    QVERIFY(QDir().mkpath(dir + QStringLiteral("/sub")));
    QVERIFY(QDir().mkpath(dir + QStringLiteral("/sub dir")));
    const QStringList files = {
        QStringLiteral("plain.txt"), QStringLiteral("two  spaces"),
        QStringLiteral("trailing space "), QStringLiteral(" leading space"),
        QStringLiteral("name -> fake arrow"), QStringLiteral(".hidden"),
        QStringLiteral("star*"), QStringLiteral("at@"), QStringLiteral("new\nline"),
        QStringLiteral("ünïcode ✓")};
    for (const QString &f : files)
        QVERIFY(regression::writeBytes(dir + QLatin1Char('/') + f, "x"));
    QVERIFY(regression::writeBytes(target.filePath(QStringLiteral("secret")), "s"));
    QVERIFY(QFile::link(target.filePath(QStringLiteral("secret")), dir + QStringLiteral("/link")));
    QVERIFY(QFile::link(QStringLiteral("sub"), dir + QStringLiteral("/dirlink")));
    QVERIFY(QFile::link(QStringLiteral("nowhere"), dir + QStringLiteral("/dangling")));

    QStringList expected = {QStringLiteral("d:sub"), QStringLiteral("d:sub dir"),
                            QStringLiteral("l:link"), QStringLiteral("L:dirlink"),
                            QStringLiteral("l:dangling")};
    for (const QString &f : files)
        expected << QStringLiteral("f:") + f;
    expected.sort();

    if (timeStyle.isEmpty())
        qunsetenv("TIME_STYLE");
    else
        qputenv("TIME_STYLE", timeStyle);
    RemoteConnection conn;
    conn.setConnectionInfo(info());
    QSignalSpy listed(&conn, &RemoteConnection::directoryListed);
    QSignalSpy failed(&conn, &RemoteConnection::connectionError);
    conn.listDirectory(dir);
    QTRY_VERIFY_WITH_TIMEOUT(listed.count() + failed.count() > 0, 10000);
    qunsetenv("TIME_STYLE");
    QVERIFY2(failed.isEmpty(), qPrintable(failed.value(0).value(0).toString()));
    QStringList actual = listed.at(0).value(0).toStringList();
    actual.sort();
    // Joined, so a failure prints both whole listings.
    QCOMPARE(actual.join(QStringLiteral(" | ")), expected.join(QStringLiteral(" | ")));
}

void TestC2Remote::listingOfMissingDirectoryFails()
{
    RemoteConnection conn;
    conn.setConnectionInfo(info());
    QSignalSpy listed(&conn, &RemoteConnection::directoryListed);
    QSignalSpy failed(&conn, &RemoteConnection::connectionError);
    conn.listDirectory(m_remoteRoot + QStringLiteral("/no such dir"));
    QTRY_VERIFY_WITH_TIMEOUT(listed.count() + failed.count() > 0, 10000);
    QCOMPARE(listed.count(), 0);
    QCOMPARE(failed.count(), 1);
}

void TestC2Remote::invalidHostUserOrPortIsRejected_data()
{
    QTest::addColumn<QString>("host");
    QTest::addColumn<QString>("user");
    QTest::addColumn<int>("port");
    QTest::addColumn<QString>("field");
    const QString bob = QStringLiteral("bob");
    const QString okHost = QStringLiteral("example.com");
    QTest::newRow("host-colon-path") << QStringLiteral("h:/etc/") << bob << 22 << "host";
    QTest::newRow("host-option") << QStringLiteral("-oProxyCommand=touch PWNED") << bob << 22 << "host";
    QTest::newRow("host-space") << QStringLiteral("a b") << bob << 22 << "host";
    QTest::newRow("host-slash") << QStringLiteral("host/x") << bob << 22 << "host";
    QTest::newRow("host-at") << QStringLiteral("eve@host") << bob << 22 << "host";
    QTest::newRow("host-empty") << QString() << bob << 22 << "host";
    QTest::newRow("host-bad-ipv6") << QStringLiteral("[nothex]") << bob << 22 << "host";
    QTest::newRow("host-empty-label") << QStringLiteral("bad..dots") << bob << 22 << "host";
    QTest::newRow("host-control") << QStringLiteral("ho\x01st") << bob << 22 << "host";
    QTest::newRow("host-trailing-newline") << QStringLiteral("example.com\n") << bob << 22 << "host";
    QTest::newRow("user-at") << okHost << QStringLiteral("bob@evil") << 22 << "user";
    QTest::newRow("user-colon") << okHost << QStringLiteral("a:b") << 22 << "user";
    QTest::newRow("user-space") << okHost << QStringLiteral("a b") << 22 << "user";
    QTest::newRow("user-tab") << okHost << QStringLiteral("a\tb") << 22 << "user";
    QTest::newRow("user-slash") << okHost << QStringLiteral("a/b") << 22 << "user";
    QTest::newRow("user-dash") << okHost << QStringLiteral("-oProxyCommand=x") << 22 << "user";
    QTest::newRow("user-control") << okHost << QStringLiteral("a\x1b" "b") << 22 << "user";
    QTest::newRow("user-empty") << okHost << QString() << 22 << "user";
    QTest::newRow("port-zero") << okHost << bob << 0 << "port";
    QTest::newRow("port-too-big") << okHost << bob << 70000 << "port";
}

// Every operation refuses with a message naming the bad field, and no ssh runs.
void TestC2Remote::invalidHostUserOrPortIsRejected()
{
    QFETCH(QString, host);
    QFETCH(QString, user);
    QFETCH(int, port);
    QFETCH(QString, field);
    RemoteConnection::ConnectionInfo ci = info();
    ci.host = host;
    ci.username = user;
    ci.port = port;
    const QString local = m_localRoot + QStringLiteral("/upload.bin");
    QVERIFY(regression::writeBytes(local, "x"));

    RemoteConnection conn;
    conn.setConnectionInfo(ci);
    QSignalSpy errors(&conn, &RemoteConnection::connectionError);
    QSignalSpy tested(&conn, &RemoteConnection::connectionTestResult);
    conn.downloadFile(remote(QStringLiteral("r.txt")), m_localRoot + QStringLiteral("/d.bin"));
    conn.uploadFile(local, remote(QStringLiteral("r.txt")));
    conn.listDirectory(m_remoteRoot);
    QVERIFY(!conn.testConnection());
    QTest::qWait(300);  // an ssh that was started anyway would log by now

    QCOMPARE(errors.count(), 3);
    for (const QList<QVariant> &e : errors)
        QVERIFY2(e.value(0).toString().contains(field, Qt::CaseInsensitive),
                 qPrintable(e.value(0).toString()));
    QCOMPARE(tested.count(), 1);
    QCOMPARE(tested.at(0).value(0).toBool(), false);
    QVERIFY(tested.at(0).value(1).toString().contains(field, Qt::CaseInsensitive));
    QCOMPARE(sshLog(), QByteArray());
    QVERIFY(!QFile::exists(m_pwnedMarker));
}

void TestC2Remote::validHostsAreAccepted_data()
{
    QTest::addColumn<QString>("host");
    QTest::addColumn<QString>("user");
    QTest::newRow("dns") << QStringLiteral("files.example.com") << QStringLiteral("bob");
    QTest::newRow("alias") << QStringLiteral("my_server") << QStringLiteral("deploy-user");
    QTest::newRow("ipv4") << QStringLiteral("192.168.1.20") << QStringLiteral("root");
    QTest::newRow("ipv6-bracketed") << QStringLiteral("[2001:db8::1]") << QStringLiteral("bob");
    QTest::newRow("ipv6-bare") << QStringLiteral("::1") << QStringLiteral("bob");
    QTest::newRow("ipv6-scoped") << QStringLiteral("[fe80::1%eth0]") << QStringLiteral("bob");
    QTest::newRow("user-dot-dollar") << QStringLiteral("example.com") << QStringLiteral("svc.web$");
}

// A valid host reaches ssh as one plain argument: IPv6 without brackets, and
// never glued to the user with '@' where a ':' could be read as a path.
void TestC2Remote::validHostsAreAccepted()
{
    QFETCH(QString, host);
    QFETCH(QString, user);
    QVERIFY(regression::writeBytes(remote(QStringLiteral("ok.txt")), "ok"));
    RemoteConnection::ConnectionInfo ci = info();
    ci.host = host;
    ci.username = user;

    RemoteConnection conn;
    conn.setConnectionInfo(ci);
    QSignalSpy done(&conn, &RemoteConnection::fileDownloaded);
    QSignalSpy failed(&conn, &RemoteConnection::connectionError);
    conn.downloadFile(remote(QStringLiteral("ok.txt")), m_localRoot + QStringLiteral("/ok.bin"));
    QTRY_VERIFY_WITH_TIMEOUT(done.count() + failed.count() > 0, 10000);
    QVERIFY2(failed.isEmpty(), qPrintable(failed.value(0).value(0).toString()));
    QString bare = host;
    if (bare.startsWith(QLatin1Char('[')))
        bare = bare.mid(1, bare.size() - 2);
    const QByteArray log = sshLog();
    QVERIFY2(log.contains(" [" + bare.toUtf8() + "] "), log.constData());
    QVERIFY2(!log.contains('@'), log.constData());
}

PRIMEEDIT_REGRESSION_MAIN(TestC2Remote)
#include "test_c2_remote.moc"
