// C2: remote editing (QA on 1.1.1, OpenSSH 8.9).
// 1. Remote paths were shell-quoted into scp's user@host:'path' argument:
//    download failed ("filename does not match request" with the legacy
//    protocol, "No such file" in SFTP mode) and SFTP-mode upload failed.
//
// No real host is ever contacted. A fake `ssh` placed first on PATH logs its
// argv and runs the remote command locally with `sh -c`, the way sshd hands a
// command to the login shell, so the "remote" filesystem is a scratch dir. A
// fake `scp` runs the real /usr/bin/scp over that fake ssh (`scp -S`), so the
// old scp-based transfers are exercised exactly as on a real server.
#include "support.h"

#include "core/remoteconnection.h"

#include <QFileInfo>
#include <QSignalSpy>

#include <sys/stat.h>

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

    // Bug 1
    void downloadKeepsPathBytesExact_data();
    void downloadKeepsPathBytesExact();
    void uploadKeepsPathBytesExact_data();
    void uploadKeepsPathBytesExact();
    void failedDownloadLeavesNoLocalFile();

private:
    RemoteConnection::ConnectionInfo info() const;
    QString remote(const QString &name) const { return m_remoteRoot + QLatin1Char('/') + name; }
    QByteArray sshLog() const { return regression::readBytes(m_logPath); }
    void addSpecialPaths();

    regression::TempDir m_fixture;
    QString m_remoteRoot;
    QString m_localRoot;
    QString m_logPath;
    QString m_failFlag;
    QString m_pwnedMarker;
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

PRIMEEDIT_REGRESSION_MAIN(TestC2Remote)
#include "test_c2_remote.moc"
