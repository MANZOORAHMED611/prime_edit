// D3 suite (test_d3_lsp_remote.h), item 6: single instance. The process cases
// launch only the build-tree $PRIMEEDIT_BIN, each in its own scratch profile
// under the ctest HOME, as test_t1_6_instance does. Sockets need a short
// directory (108-byte sun_path), so like T1.6 the suite makes its own under
// /tmp and removes it afterwards.
#include "support.h"
#include "test_d3_lsp_remote.h"

#include "core/singleinstance.h"

#include <QCryptographicHash>
#include <QLocalServer>
#include <QLockFile>
#include <QProcess>
#include <QTemporaryDir>

#include <atomic>
#include <thread>

#include <sys/stat.h>
#include <unistd.h>

namespace {

QTemporaryDir &shortDir()
{
    static QTemporaryDir dir(QStringLiteral("/tmp/pe-d3-XXXXXX"));
    ::chmod(QFile::encodeName(dir.path()).constData(), 0700);
    return dir;
}

// Sets an environment variable for one scope.
class EnvGuard
{
public:
    EnvGuard(const char *name, const QByteArray &value) : m_name(name), m_old(qgetenv(name)), m_had(qEnvironmentVariableIsSet(name))
    {
        qputenv(name, value);
    }
    ~EnvGuard() { m_had ? qputenv(m_name, m_old) : qunsetenv(m_name); }

private:
    const char *m_name;
    QByteArray m_old;
    bool m_had;
};

// Points the socket fallback at shortDir() for one scope.
struct FallbackGuard {
    FallbackGuard() { SingleInstance::setFallbackSocketDirForTest(shortDir().path()); }
    ~FallbackGuard() { SingleInstance::setFallbackSocketDirForTest(QString()); }
    QString dir() const { return shortDir().path() + QStringLiteral("/prime-edit-") + QString::number(::geteuid()); }
};

// A runtime dir whose socket path cannot fit sun_path.
QString longRuntimeDir()
{
    const QString dir = QDir::homePath() + QLatin1Char('/') + QString(70, QLatin1Char('r')) + QLatin1Char('/')
                        + QString(40, QLatin1Char('u'));
    QDir().mkpath(dir);
    ::chmod(QFile::encodeName(dir).constData(), 0700);
    return dir;
}

struct Profile {
    QString root;
    QString dataHome() const { return root + QStringLiteral("/data"); }
    QString appData() const { return dataHome() + QStringLiteral("/PrimeEdit/PrimeEdit"); }
};

Profile makeProfile(const QString &name)
{
    Profile profile{QDir::homePath() + QStringLiteral("/d3-") + name};
    QDir(profile.root).removeRecursively();
    QDir().mkpath(profile.appData());
    QDir().mkpath(profile.root + QStringLiteral("/config"));
    return profile;
}

QString socketPathFor(const Profile &profile)
{
    const QByteArray hash = QCryptographicHash::hash(profile.appData().toUtf8(), QCryptographicHash::Sha1).toHex();
    return shortDir().path() + QStringLiteral("/prime-edit-") + QString::fromLatin1(hash.left(16))
           + QStringLiteral(".sock");
}

// Launches the binary as a second instance of profile; its stderr, or a
// message on failure. *exitCode gets its exit code.
QString launchSecond(const Profile &profile, int *exitCode)
{
    const QString bin = qEnvironmentVariable("PRIMEEDIT_BIN");
    if (!QFileInfo(bin).isExecutable() || bin.startsWith(QStringLiteral("/usr/")))
        return QStringLiteral("refusing to run '%1'").arg(bin);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("XDG_DATA_HOME"), profile.dataHome());
    env.insert(QStringLiteral("XDG_CONFIG_HOME"), profile.root + QStringLiteral("/config"));
    env.insert(QStringLiteral("XDG_RUNTIME_DIR"), shortDir().path());
    env.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));
    QProcess second;
    second.setProcessEnvironment(env);
    second.start(bin, {profile.root + QStringLiteral("/a.txt")});
    second.waitForStarted(5000);
    // The event loop keeps turning, so a listening holder accepts the connection.
    (void)QTest::qWaitFor([&] { return second.state() == QProcess::NotRunning; }, 20000);
    if (second.state() != QProcess::NotRunning) {
        second.kill();
        second.waitForFinished(5000);
    }
    *exitCode = second.exitStatus() == QProcess::NormalExit ? second.exitCode() : -1;
    return QString::fromLocal8Bit(second.readAllStandardError());
}

}  // namespace

// Item 6: with a long XDG_RUNTIME_DIR (or none and a long data dir) the socket
// path passed sun_path's 108 bytes, listen() failed, and every later launch
// fell through to the error. A short private directory is used instead.
void TestD3LspRemote::longSocketPathFallsBackToShortPrivateDir()
{
    QVERIFY(shortDir().isValid());
    EnvGuard runtime("XDG_RUNTIME_DIR", QFile::encodeName(longRuntimeDir()));
    FallbackGuard fallback;
    const QString name = SingleInstance::serverName();
    QVERIFY2(QFile::encodeName(name).size() < 108, qPrintable(name));
    QVERIFY2(name.startsWith(fallback.dir() + QLatin1Char('/')), qPrintable(name));
    struct stat st {};
    QVERIFY(::lstat(QFile::encodeName(fallback.dir()).constData(), &st) == 0);
    QVERIFY(S_ISDIR(st.st_mode));
    QCOMPARE(st.st_mode & 07777, mode_t(0700));
    QCOMPARE(st.st_uid, ::geteuid());

    SingleInstance holder;
    QVERIFY(holder.acquire());
    QVERIFY2(holder.listen(), qPrintable(name));
    std::atomic<bool> done{false};
    bool acked = false;
    std::thread client([&] {
        acked = SingleInstance::forward({QStringLiteral("/tmp/d3-forwarded.txt")}, 0);
        done = true;
    });
    QTRY_VERIFY_WITH_TIMEOUT(done.load(), 10000);
    client.join();
    QVERIFY(acked);
}

// Item 6: the fallback directory is used only when it is a real directory
// owned by this user: a planted symlink is refused and nothing is created
// through it. E1 item 7: single instance then stays on, in a randomised
// private directory beside it (prime-edit-<uid>-XXXXXX), which a second
// launch finds again; before, the long name stayed and listen() failed.
void TestD3LspRemote::unsafeFallbackDirIsRefused()
{
    QVERIFY(shortDir().isValid());
    EnvGuard runtime("XDG_RUNTIME_DIR", QFile::encodeName(longRuntimeDir()));
    FallbackGuard fallback;
    QDir(fallback.dir()).removeRecursively();
    const QString elsewhere = shortDir().path() + QStringLiteral("/elsewhere");
    QVERIFY(QDir().mkpath(elsewhere));
    QVERIFY(QFile::link(elsewhere, fallback.dir()));
    const QString name = SingleInstance::serverName();
    QVERIFY2(!name.startsWith(fallback.dir() + QLatin1Char('/')), qPrintable(name));
    QVERIFY2(name.startsWith(fallback.dir() + QLatin1Char('-')), qPrintable(name));
    QCOMPARE(SingleInstance::serverName(), name);  // what a second launch computes
    const QString dir = QFileInfo(name).absolutePath();
    struct stat st {};
    QVERIFY(::lstat(QFile::encodeName(dir).constData(), &st) == 0);
    QVERIFY(S_ISDIR(st.st_mode));
    QCOMPARE(st.st_mode & 07777, mode_t(0700));
    QCOMPARE(st.st_uid, ::geteuid());
    {
        SingleInstance holder;
        QVERIFY(holder.acquire());
        QVERIFY2(holder.listen(), qPrintable(name));
        std::atomic<bool> done{false};
        bool acked = false;
        std::thread client([&] {
            acked = SingleInstance::forward({QStringLiteral("/tmp/d3-forwarded.txt")}, 0);
            done = true;
        });
        QTRY_VERIFY_WITH_TIMEOUT(done.load(), 10000);
        client.join();
        QVERIFY(acked);
    }
    QVERIFY(QDir(elsewhere).isEmpty());
    QFile::remove(fallback.dir());
    QDir(dir).removeRecursively();
}

// E1 m1: two launches racing past a squatted fallback can each mkdtemp a
// directory. The holder listened in its own, which sorts second; a later
// launch picks the first by name and found no one there. A forward now
// tries each of our randomised directories, in name order.
void TestD3LspRemote::forwardFindsHolderInLaterRandomisedDir()
{
    QVERIFY(shortDir().isValid());
    EnvGuard runtime("XDG_RUNTIME_DIR", QFile::encodeName(longRuntimeDir()));
    FallbackGuard fallback;
    QDir(fallback.dir()).removeRecursively();
    const QString elsewhere = shortDir().path() + QStringLiteral("/elsewhere-m1");
    QVERIFY(QDir().mkpath(elsewhere));
    QVERIFY(QFile::link(elsewhere, fallback.dir()));
    const QString later = fallback.dir() + QStringLiteral("-zzzzzz");
    const QString earlier = fallback.dir() + QStringLiteral("-aaaaaa");
    QVERIFY(::mkdir(QFile::encodeName(later).constData(), 0700) == 0);
    {
        SingleInstance holder;
        QVERIFY(holder.acquire());
        QVERIFY(holder.listen());  // in "later", the only one so far
        QVERIFY2(SingleInstance::serverName().startsWith(later + QLatin1Char('/')),
                 qPrintable(SingleInstance::serverName()));
        QVERIFY(::mkdir(QFile::encodeName(earlier).constData(), 0700) == 0);  // the racing launch's
        QVERIFY(SingleInstance::serverName().startsWith(earlier + QLatin1Char('/')));
        std::atomic<bool> done{false};
        bool acked = false;
        std::thread client([&] {
            acked = SingleInstance::forward({QStringLiteral("/tmp/d3-forwarded.txt")}, 0);
            done = true;
        });
        QTRY_VERIFY_WITH_TIMEOUT(done.load(), 10000);
        client.join();
        QVERIFY(acked);
    }
    QFile::remove(fallback.dir());
    QDir(earlier).removeRecursively();
    QDir(later).removeRecursively();
}

// Item 6 (backlog gate g): a holder that accepts but is busy past the 5 s ack
// timeout made the second launch say "not responding", though the request was
// queued and may still open. The message now says so.
void TestD3LspRemote::unansweredForwardSaysFilesMayStillOpen()
{
    QVERIFY(shortDir().isValid());
    const Profile profile = makeProfile(QStringLiteral("noack"));
    QLockFile lock(profile.appData() + QStringLiteral("/instance.lock"));
    QVERIFY(lock.tryLock(0));
    QLocalServer server;
    QLocalServer::removeServer(socketPathFor(profile));
    QVERIFY2(server.listen(socketPathFor(profile)), qPrintable(server.errorString()));
    int exitCode = 0;
    const QString err = launchSecond(profile, &exitCode);
    QCOMPARE(exitCode, 1);
    QVERIFY2(!err.contains(QStringLiteral("not responding")), qPrintable(err));
    QVERIFY2(err.contains(QStringLiteral("may still open")), qPrintable(err));
}

// Item 6: the profile is locked but nothing listens (its socket could not be
// created): the launch must say the files were not opened.
void TestD3LspRemote::unreachableHolderSaysFilesWereNotOpened()
{
    QVERIFY(shortDir().isValid());
    const Profile profile = makeProfile(QStringLiteral("unreachable"));
    QLockFile lock(profile.appData() + QStringLiteral("/instance.lock"));
    QVERIFY(lock.tryLock(0));
    QLocalServer::removeServer(socketPathFor(profile));
    int exitCode = 0;
    const QString err = launchSecond(profile, &exitCode);
    QCOMPARE(exitCode, 1);
    QVERIFY2(!err.contains(QStringLiteral("not responding")), qPrintable(err));
    QVERIFY2(err.contains(QStringLiteral("were not opened")), qPrintable(err));
}
