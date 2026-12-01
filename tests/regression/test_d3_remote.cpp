// D3 suite (test_d3_lsp_remote.h), item 5: remote upload. A fake `ssh` first
// on PATH runs the remote command locally with `sh -c`, as sshd hands it to
// the login shell (the test_c2_remote pattern), so the "remote" filesystem is
// a scratch dir and no host is ever contacted. A fake remote-side `cat`
// stands in for a connection that drops mid-transfer.
#include "support.h"
#include "test_d3_lsp_remote.h"

#include "core/remoteconnection.h"

#include <QDir>
#include <QFileInfo>
#include <QSignalSpy>

#include <sys/stat.h>
#include <unistd.h>

namespace {

const char *const kFakeSsh = R"SH(#!/bin/sh
# Fake ssh for tests: never connects anywhere.
{ printf 'ARGV'; for a in "$@"; do printf ' [%s]' "$a"; done; printf '\n'; } >> "$FAKE_SSH_LOG"
while [ $# -gt 0 ]; do
  case "$1" in
    --) shift; break ;;
    -[BbcDEeFIiJLlmOoPpQRSWw]) shift 2 ;;
    -*) shift ;;
    *) break ;;
  esac
done
shift  # the host
cd "$FAKE_REMOTE_HOME" || exit 1  # sshd starts the command in the home dir
exec sh -c "$*"
)SH";

regression::TempDir *g_fixture = nullptr;

QString remoteRoot() { return g_fixture->filePath(QStringLiteral("remote")); }
QString localFile() { return g_fixture->filePath(QStringLiteral("local.bin")); }

bool writeExecutable(const QString &path, const QByteArray &body)
{
    return regression::writeBytes(path, body)
        && QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
}

// A remote-side `cat` first on PATH for one test: with no arguments (the
// form that reads the upload from stdin) it runs body; otherwise the real cat.
class RemoteCat
{
public:
    explicit RemoteCat(const QByteArray &body) : m_oldPath(qgetenv("PATH"))
    {
        const QString dir = g_fixture->filePath(QStringLiteral("remote-bin"));
        m_ok = QDir().mkpath(dir)
               && writeExecutable(dir + QStringLiteral("/cat"),
                                  "#!/bin/sh\nif [ $# -eq 0 ]; then\n" + body + "\nfi\nexec /bin/cat \"$@\"\n");
        qputenv("PATH", QFile::encodeName(dir) + ':' + m_oldPath);
    }
    ~RemoteCat() { qputenv("PATH", m_oldPath); }
    bool isValid() const { return m_ok; }

private:
    QByteArray m_oldPath;
    bool m_ok = false;
};

RemoteConnection::ConnectionInfo info()
{
    RemoteConnection::ConnectionInfo ci;
    ci.name = QStringLiteral("fake");
    ci.host = QStringLiteral("fakehost.invalid");
    ci.username = QStringLiteral("bob");
    ci.authMethod = QStringLiteral("key");
    return ci;
}

// Uploads localFile() to remotePath; true when fileUploaded was emitted.
bool upload(const QString &remotePath, QString *error = nullptr)
{
    RemoteConnection conn;
    conn.setConnectionInfo(info());
    QSignalSpy done(&conn, &RemoteConnection::fileUploaded);
    QSignalSpy failed(&conn, &RemoteConnection::connectionError);
    conn.uploadFile(localFile(), remotePath);
    (void)QTest::qWaitFor([&] { return done.count() + failed.count() > 0; }, 10000);
    if (error && !failed.isEmpty())
        *error = failed.constFirst().constFirst().toString();
    return !done.isEmpty();
}

struct stat statOf(const QString &path)
{
    struct stat st {};
    ::lstat(QFile::encodeName(path).constData(), &st);
    return st;
}

QStringList remoteEntries()
{
    return QDir(remoteRoot()).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                                        QDir::Name);
}

}  // namespace

void TestD3LspRemote::initTestCase()
{
    static regression::TempDir fixture;
    g_fixture = &fixture;
    QVERIFY(fixture.isValid());
    const QString bin = fixture.filePath(QStringLiteral("bin"));
    QVERIFY(QDir().mkpath(bin) && QDir().mkpath(remoteRoot()));
    QVERIFY(writeExecutable(bin + QStringLiteral("/ssh"), kFakeSsh));
    qputenv("PATH", QFile::encodeName(bin) + ':' + qgetenv("PATH"));
    qputenv("FAKE_SSH_LOG", QFile::encodeName(fixture.filePath(QStringLiteral("ssh.log"))));
    qputenv("FAKE_REMOTE_HOME", QFile::encodeName(fixture.path()));
}

void TestD3LspRemote::droppedUploadLeavesRemoteFileIntact_data()
{
    QTest::addColumn<QByteArray>("remoteCat");
    // The link drops after 5 bytes: sshd closes the command's stdin, so cat
    // sees end of file and exits 0, or the command dies with an error.
    QTest::newRow("eof after 5 bytes") << QByteArray("head -c 5; exit 0");
    QTest::newRow("error after 5 bytes") << QByteArray("head -c 5; echo 'fake: link dropped' >&2; exit 1");
}

// Item 5: upload was `cat > path`, which truncates the target before the
// first byte arrives: a dropped connection left it cut short, and an early
// end of file was even reported as success. The target is now untouched
// until every byte has arrived, and no temp file is left behind.
void TestD3LspRemote::droppedUploadLeavesRemoteFileIntact()
{
    QFETCH(QByteArray, remoteCat);
    const QString target = remoteRoot() + QStringLiteral("/it's $(x).txt");
    QVERIFY(regression::writeBytes(target, "old content\n"));
    QVERIFY(regression::writeBytes(localFile(), "new content that is longer than five bytes\n"));
    const QStringList before = remoteEntries();
    RemoteCat cat(remoteCat);
    QVERIFY(cat.isValid());
    QString error;
    QVERIFY2(!upload(target, &error), "a cut-short upload was reported as saved");
    QVERIFY(!error.isEmpty());
    QCOMPARE(regression::readBytes(target), QByteArray("old content\n"));
    QCOMPARE(remoteEntries(), before);
}

// Item 5: the target is rewritten in place, as before, so it keeps its mode,
// inode (and so owner and group), hard links, and a symlink stays a symlink.
void TestD3LspRemote::uploadKeepsModeInodeAndLinks()
{
    const QString target = remoteRoot() + QStringLiteral("/keep.txt");
    const QString hardLink = remoteRoot() + QStringLiteral("/keep-link.txt");
    const QString symLink = remoteRoot() + QStringLiteral("/sym.txt");
    QFile::remove(target), QFile::remove(hardLink), QFile::remove(symLink);
    QVERIFY(regression::writeBytes(target, "old\n"));
    QVERIFY(::chmod(QFile::encodeName(target).constData(), 0640) == 0);
    QVERIFY(::link(QFile::encodeName(target).constData(), QFile::encodeName(hardLink).constData()) == 0);
    QVERIFY(QFile::link(QStringLiteral("keep.txt"), symLink));
    const struct stat before = statOf(target);
    const QStringList entries = remoteEntries();
    QVERIFY(regression::writeBytes(localFile(), "new content\n"));
    QString error;
    QVERIFY2(upload(symLink, &error), qPrintable(error));
    QCOMPARE(regression::readBytes(target), QByteArray("new content\n"));
    QCOMPARE(regression::readBytes(hardLink), QByteArray("new content\n"));
    QVERIFY(QFileInfo(symLink).isSymLink());
    const struct stat after = statOf(target);
    QCOMPARE(after.st_ino, before.st_ino);
    QCOMPARE(after.st_mode & 07777, mode_t(0640));
    QCOMPARE(after.st_nlink, nlink_t(2));
    QCOMPARE(remoteEntries(), entries);
}

// Item 5: a new file gets the remote umask's default mode, as `cat >` gave
// it, not the temp file's 0600.
void TestD3LspRemote::uploadOfNewFileGetsDefaultMode()
{
    const QString target = remoteRoot() + QStringLiteral("/brand new.txt");
    QFile::remove(target);
    QVERIFY(regression::writeBytes(localFile(), "fresh\n"));
    QString error;
    QVERIFY2(upload(target, &error), qPrintable(error));
    QCOMPARE(regression::readBytes(target), QByteArray("fresh\n"));
    const mode_t mask = ::umask(0);
    ::umask(mask);
    QCOMPARE(statOf(target).st_mode & 07777, mode_t(0666 & ~mask));
}

// Item 5: a writable file in a directory the user cannot write to (no temp
// file beside it) still uploads: the temp file goes to the remote $TMPDIR.
void TestD3LspRemote::uploadIntoReadOnlyDirectoryUsesTmpdir()
{
    const QString dir = remoteRoot() + QStringLiteral("/locked");
    const QString target = dir + QStringLiteral("/file.txt");
    QVERIFY(QDir().mkpath(dir));
    QVERIFY(regression::writeBytes(target, "old\n"));
    QVERIFY(::chmod(QFile::encodeName(dir).constData(), 0500) == 0);
    QVERIFY(regression::writeBytes(localFile(), "new content\n"));
    QString error;
    const bool uploaded = upload(target, &error);
    ::chmod(QFile::encodeName(dir).constData(), 0700);
    QVERIFY2(uploaded, qPrintable(error));
    QCOMPARE(regression::readBytes(target), QByteArray("new content\n"));
    QCOMPARE(QDir(dir).entryList(QDir::Files | QDir::Hidden), QStringList{QStringLiteral("file.txt")});
    QVERIFY(QDir(QDir::tempPath()).entryList({QStringLiteral("prime-edit-upload.*")}, QDir::Files).isEmpty());
}
