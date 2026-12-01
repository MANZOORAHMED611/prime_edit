#include "remotefilestore.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {

// "<n>.unsynced" beside a copy's numbered subdirectory <n>, holding the upload
// target, while the host lacks the copy's content. It sits outside the
// subdirectory so no remote file name can collide with it, and the
// subdirectory holds nothing but the copy.
const QLatin1String kUnsyncedSuffix(".unsynced");

QString markerFor(const QString &localPath)
{
    return QFileInfo(localPath).absolutePath() + kUnsyncedSuffix;
}

// Creates a new 0700 directory under parent named <stamp>-<n>; empty on failure.
QString makeKeptDirectory(const QString &parent)
{
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    for (int n = 1; n < 1000; ++n) {
        const QString dir = parent + QStringLiteral("/%1-%2").arg(stamp).arg(n);
        if (::mkdir(QFile::encodeName(dir).constData(), 0700) == 0)
            return dir;
        if (errno != EEXIST)
            return QString();
    }
    return QString();
}

// Moves the copy of one unsynced marker into a new kept directory, with a
// "<name>.remote-target.txt" naming where it was to be uploaded. Returns the
// kept copy's path, or empty when it was not moved (it stays where it is).
QString keepCopy(const QString &marker, const QString &keptRoot)
{
    const QString sub = marker.chopped(kUnsyncedSuffix.size());
    // Hidden too: .env and .bashrc are copies like any other.
    const QStringList names = QDir(sub).entryList(QDir::Files | QDir::Hidden | QDir::System);
    if (names.size() != 1 || !QDir().mkpath(keptRoot))
        return QString();
    QFile::setPermissions(keptRoot, QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                        | QFileDevice::ExeOwner);
    const QString dest = makeKeptDirectory(keptRoot);
    if (dest.isEmpty())
        return QString();
    const QString kept = dest + QLatin1Char('/') + names.first();
    if (!QFile::rename(sub + QLatin1Char('/') + names.first(), kept)) {
        QDir().rmdir(dest);
        return QString();
    }
    QFile::rename(marker, kept + QStringLiteral(".remote-target.txt"));
    QDir().rmdir(sub);
    return kept;
}

QStringList unsyncedMarkersIn(const QString &root)
{
    QStringList markers;
    const QStringList names = QDir(root).entryList({QLatin1Char('*') + kUnsyncedSuffix},
                                                   QDir::Files | QDir::Hidden);
    for (const QString &name : names)
        markers << root + QLatin1Char('/') + name;
    return markers;
}

// Keeps every unsynced copy under root (a store directory). A copy that could
// not be moved is reported with the path where it still is.
RemoteFileStore::KeepResult preserveCopiesIn(const QString &root)
{
    RemoteFileStore::KeepResult result;
    for (const QString &marker : unsyncedMarkersIn(root)) {
        const QString path = keepCopy(marker, RemoteFileStore::keptRoot());
        if (!path.isEmpty()) {
            result.kept << path;
            continue;
        }
        const QString sub = marker.chopped(kUnsyncedSuffix.size());
        const QStringList left = QDir(sub).entryList(QDir::Files | QDir::Hidden | QDir::System);
        result.notMoved << (left.isEmpty() ? sub : sub + QLatin1Char('/') + left.first());
    }
    return result;
}

const QLatin1String kOwnerFile(".owner");

bool hasUnsyncedCopy(const QString &root)
{
    return !unsyncedMarkersIn(root).isEmpty();
}

// A directory a dead PrimeEdit session left: not a symlink, this user's, mode
// 0700, and nobody holds the flock on its .owner. A live editor holds that
// lock for its whole life; a pid would read as dead for an editor in another
// PID namespace (flatpak, snap, a container) that shares /tmp.
bool isAbandonedSessionDir(const QString &dir)
{
    struct stat st {};
    if (::lstat(QFile::encodeName(dir).constData(), &st) != 0 || !S_ISDIR(st.st_mode)
        || st.st_uid != ::getuid() || (st.st_mode & 07777) != 0700)
        return false;
    const QByteArray owner = QFile::encodeName(dir + QLatin1Char('/') + kOwnerFile);
    const int fd = ::open(owner.constData(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0)
        return false;  // not written by this version: leave it alone
    const bool unlocked = ::flock(fd, LOCK_EX | LOCK_NB) == 0;
    ::close(fd);
    return unlocked;
}

// Creates <dir>/.owner already locked (written under another name, locked,
// then renamed), so no sweep can ever see it unlocked. Returns the fd to keep
// open, or -1.
int createLockedOwnerFile(const QString &dir)
{
    const QByteArray temp = QFile::encodeName(dir + QStringLiteral("/.owner.new"));
    const int fd = ::open(temp.constData(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd < 0)
        return -1;
    const QByteArray pid = QByteArray::number(qint64(::getpid())) + '\n';  // for people
    if (::flock(fd, LOCK_EX | LOCK_NB) != 0 || ::write(fd, pid.constData(), size_t(pid.size())) < 0
        || ::rename(temp.constData(), QFile::encodeName(dir + QLatin1Char('/') + kOwnerFile)) != 0) {
        ::close(fd);
        return -1;
    }
    return fd;
}

} // namespace

// ── RemoteFileStore ─────────────────────────────────────────────────

RemoteFileStore::RemoteFileStore()
    : m_dir(QDir::tempPath() + QStringLiteral("/prime-edit-remote-XXXXXX"))
{
    if (m_dir.isValid())
        m_ownerFd = createLockedOwnerFile(m_dir.path());
}

RemoteFileStore::~RemoteFileStore()
{
    preserveUnsynced();
    // A copy that could not be moved must not be deleted with the directory.
    if (m_dir.isValid() && hasUnsyncedCopy(m_dir.path()))
        m_dir.setAutoRemove(false);
    if (m_ownerFd >= 0)
        ::close(m_ownerFd);  // a directory left behind is now recoverable
}

bool RemoteFileStore::isValid() const
{
    return m_dir.isValid();
}

QString RemoteFileStore::path() const
{
    return m_dir.path();
}

QString RemoteFileStore::newLocalPath(const QString &remotePath)
{
    if (!m_dir.isValid())
        return QString();
    QString name = QFileInfo(remotePath).fileName();
    if (name.isEmpty() || name == QLatin1String(".") || name == QLatin1String(".."))
        name = QStringLiteral("remote-file");
    // mkdir, not mkpath: an existing entry (never expected) is skipped, not reused
    for (int attempt = 0; attempt < 1000; ++attempt) {
        const QString sub = m_dir.filePath(QString::number(++m_next));
        if (::mkdir(QFile::encodeName(sub).constData(), 0700) == 0)
            return sub + QLatin1Char('/') + name;
        if (errno != EEXIST)
            return QString();
    }
    return QString();
}

bool RemoteFileStore::owns(const QString &localPath) const
{
    const QString sub = QFileInfo(localPath).absolutePath();
    return m_dir.isValid()
           && QFileInfo(sub).absolutePath() == QFileInfo(m_dir.path()).absoluteFilePath();
}

void RemoteFileStore::removeLocalCopy(const QString &localPath)
{
    if (!owns(localPath) || QFile::exists(markerFor(localPath)))
        return;  // not ours, or the host lacks its content: never deleted
    QFile::remove(localPath);
    QDir().rmdir(QFileInfo(localPath).absolutePath());
}

void RemoteFileStore::setUnsynced(const QString &localPath, const QString &target)
{
    if (!owns(localPath))
        return;
    QFile marker(markerFor(localPath));
    if (marker.open(QIODevice::WriteOnly | QIODevice::Truncate))
        marker.write(target.toUtf8() + '\n');
}

void RemoteFileStore::setSynced(const QString &localPath)
{
    if (owns(localPath))
        QFile::remove(markerFor(localPath));
}

RemoteFileStore::KeepResult RemoteFileStore::preserveUnsynced()
{
    return m_dir.isValid() ? preserveCopiesIn(m_dir.path()) : KeepResult();
}

QString RemoteFileStore::keptRoot()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
           + QStringLiteral("/unsynced-remote-copies");
}

RemoteFileStore::KeepResult RemoteFileStore::recoverLeftovers()
{
    KeepResult result;
    const QDir tmp(QDir::tempPath());
    const QStringList dirs = tmp.entryList({QStringLiteral("prime-edit-remote-*")},
                                           QDir::Dirs | QDir::Hidden | QDir::NoSymLinks);
    for (const QString &name : dirs) {
        const QString dir = tmp.filePath(name);
        if (!isAbandonedSessionDir(dir))
            continue;
        const KeepResult kept = preserveCopiesIn(dir);
        result.kept << kept.kept;
        result.notMoved << kept.notMoved;
        if (!hasUnsyncedCopy(dir))
            QDir(dir).removeRecursively();  // only synced copies are left
    }
    return result;
}
