#include "remotefilestore.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

#include <cerrno>
#include <csignal>
#include <sys/stat.h>
#include <unistd.h>

namespace {

// In a copy's subdirectory: present while the host lacks the copy's content.
const QLatin1String kUnsyncedMarker(".unsynced");

QString markerFor(const QString &localPath)
{
    return QFileInfo(localPath).absolutePath() + QLatin1Char('/') + kUnsyncedMarker;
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

// Moves the copy in one unsynced subdirectory into a new kept directory, with
// a "<name>.remote-target.txt" naming where it was to be uploaded. Returns the
// kept copy's path, or empty when nothing was moved (the copy stays put).
QString keepCopy(const QString &sub, const QString &keptRoot)
{
    const QStringList names = QDir(sub).entryList(QDir::Files | QDir::NoDotAndDotDot);
    if (names.size() != 1 || !QDir().mkpath(keptRoot))
        return QString();
    QFile::setPermissions(keptRoot, QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                        | QFileDevice::ExeOwner);
    const QString dest = makeKeptDirectory(keptRoot);
    if (dest.isEmpty())
        return QString();
    const QString kept = dest + QLatin1Char('/') + names.first();
    if (!QFile::rename(sub + QLatin1Char('/') + names.first(), kept))
        return QString();
    QFile::rename(sub + QLatin1Char('/') + kUnsyncedMarker,
                  kept + QStringLiteral(".remote-target.txt"));
    QDir().rmdir(sub);
    return kept;
}

// Keeps every unsynced copy under root (a store directory).
QStringList preserveCopiesIn(const QString &root)
{
    QStringList kept;
    const QStringList subs = QDir(root).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &name : subs) {
        const QString sub = root + QLatin1Char('/') + name;
        if (!QFile::exists(sub + QLatin1Char('/') + kUnsyncedMarker))
            continue;
        const QString path = keepCopy(sub, RemoteFileStore::keptRoot());
        if (!path.isEmpty())
            kept << path;
    }
    return kept;
}

const QLatin1String kOwnerFile(".owner");

bool hasUnsyncedCopy(const QString &root)
{
    const QStringList subs = QDir(root).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &name : subs) {
        if (QFile::exists(root + QLatin1Char('/') + name + QLatin1Char('/') + kUnsyncedMarker))
            return true;
    }
    return false;
}

// A directory another, dead PrimeEdit session left: not a symlink, this
// user's, mode 0700, with an owner pid that no longer runs.
bool isAbandonedSessionDir(const QString &dir)
{
    struct stat st {};
    if (::lstat(QFile::encodeName(dir).constData(), &st) != 0 || !S_ISDIR(st.st_mode)
        || st.st_uid != ::getuid() || (st.st_mode & 07777) != 0700)
        return false;
    QFile owner(dir + QLatin1Char('/') + kOwnerFile);
    if (!owner.open(QIODevice::ReadOnly))
        return false;  // not written by this version: leave it alone
    bool ok = false;
    const qint64 pid = owner.readAll().trimmed().toLongLong(&ok);
    if (!ok || pid <= 0 || pid == ::getpid())
        return false;
    return ::kill(pid_t(pid), 0) != 0 && errno == ESRCH;
}

} // namespace

// ── RemoteFileStore ─────────────────────────────────────────────────

RemoteFileStore::RemoteFileStore()
    : m_dir(QDir::tempPath() + QStringLiteral("/prime-edit-remote-XXXXXX"))
{
    QFile owner(m_dir.filePath(kOwnerFile));
    if (m_dir.isValid() && owner.open(QIODevice::WriteOnly))
        owner.write(QByteArray::number(qint64(::getpid())));
}

RemoteFileStore::~RemoteFileStore()
{
    preserveUnsynced();
    // A copy that could not be moved must not be deleted with the directory.
    if (m_dir.isValid() && hasUnsyncedCopy(m_dir.path()))
        m_dir.setAutoRemove(false);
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

QStringList RemoteFileStore::preserveUnsynced()
{
    return m_dir.isValid() ? preserveCopiesIn(m_dir.path()) : QStringList();
}

QString RemoteFileStore::keptRoot()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
           + QStringLiteral("/unsynced-remote-copies");
}

QStringList RemoteFileStore::recoverLeftovers()
{
    QStringList kept;
    const QDir tmp(QDir::tempPath());
    const QStringList dirs = tmp.entryList({QStringLiteral("prime-edit-remote-*")},
                                           QDir::Dirs | QDir::Hidden | QDir::NoSymLinks);
    for (const QString &name : dirs) {
        const QString dir = tmp.filePath(name);
        if (!isAbandonedSessionDir(dir))
            continue;
        kept << preserveCopiesIn(dir);
        if (!hasUnsyncedCopy(dir))
            QDir(dir).removeRecursively();  // only synced copies are left
    }
    return kept;
}
