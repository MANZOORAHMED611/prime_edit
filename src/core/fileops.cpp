#include "fileops.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QUrl>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

// glibc 2.28+ defines it in <stdio.h> under _GNU_SOURCE; the kernel value is fixed.
#ifndef RENAME_NOREPLACE
#define RENAME_NOREPLACE (1 << 0)
#endif

// C1 (spec 5): the only rename here is renameat2(RENAME_NOREPLACE) and the
// only removal is the stray .trashinfo of spec 3.5 step 5. Each sits on one
// line carrying the permit tag that test_s2_no_permanent_delete counts; any
// other deleting, replacing or truncating call fails that test.

namespace {

constexpr int kNameMaxBytes = 255;  // NAME_MAX
constexpr qint64 kTrashInfoMaxBytes = 64 * 1024;

const char *const kCreateFailed = QT_TRANSLATE_NOOP("FileOps", "Could not create '%1': %2.");
const char *const kRenameFailed = QT_TRANSLATE_NOOP("FileOps", "Could not rename '%1': %2.");

FileOps::TestHooks &hooks()
{
    static FileOps::TestHooks instance;
    return instance;
}

QString tr(const char *text)
{
    return QCoreApplication::translate("FileOps", text);
}

QByteArray enc(const QString &path)
{
    return QFile::encodeName(path);
}

QString nameOf(const QString &path)
{
    return QFileInfo(path).fileName();
}

FileOpResult success(const QString &finalPath)
{
    return FileOpResult{true, FileOpError::None, QString(), finalPath};
}

FileOpResult failure(FileOpError kind, const QString &message, const QString &finalPath)
{
    return FileOpResult{false, kind, message, finalPath};
}

// Classifies the errno of FileOps' own system call on target.
FileOpResult systemFailure(int err, const QString &target, const char *otherText,
                           const QString &unchanged)
{
    if (err == EEXIST)
        return failure(FileOpError::AlreadyExists, tr("'%1' already exists.").arg(nameOf(target)), unchanged);
    return failure(FileOpError::SystemError,
                   tr(otherText).arg(nameOf(target), QString::fromLocal8Bit(std::strerror(err))), unchanged);
}

bool isWritableDir(const QString &path, bool followLinks)
{
    struct stat st {};
    const int rc = followLinks ? ::stat(enc(path).constData(), &st) : ::lstat(enc(path).constData(), &st);
    return rc == 0 && S_ISDIR(st.st_mode) && ::access(enc(path).constData(), W_OK | X_OK) == 0;
}

// Spec 3.5 step 2: the Trash and its files/ and info/ are each a real, writable
// folder, or absent with a writable parent so Qt can create them. Qt's
// mkdir is not recursive, so an absent parent is unusable.
bool trashUsable(const QString &trash)
{
    if (trash.isEmpty())
        return false;
    struct stat st {};
    if (::lstat(enc(trash).constData(), &st) != 0)
        return errno == ENOENT && isWritableDir(QFileInfo(trash).absolutePath(), true);
    if (!isWritableDir(trash, false))
        return false;
    for (const QString &sub : {QStringLiteral("/files"), QStringLiteral("/info")}) {
        if (::lstat(enc(trash + sub).constData(), &st) == 0) {
            if (!isWritableDir(trash + sub, false))
                return false;
        } else if (errno != ENOENT) {
            return false;
        }
    }
    return true;
}

// The device the Trash is (or will be created) on; -1 when unknown.
qint64 trashDevice(const QString &trash)
{
    struct stat st {};
    if (::stat(enc(trash).constData(), &st) == 0
        || ::stat(enc(QFileInfo(trash).absolutePath()).constData(), &st) == 0)
        return qint64(st.st_dev);
    return -1;
}

bool onHomeDevice(dev_t device)
{
    if (hooks().homeDevice >= 0)
        return qint64(device) == hooks().homeDevice;
    struct stat home {};
    return ::stat(enc(QDir::homePath()).constData(), &home) == 0 && home.st_dev == device;
}

// $topdir: walk up from the item's resolved path while the device stays the same.
QString mountPointOf(const QString &path, dev_t device)
{
    if (!hooks().mountPoint.isEmpty())
        return hooks().mountPoint;
    QString top = QFileInfo(path).canonicalFilePath();
    if (top.isEmpty())
        top = QFileInfo(path).absoluteFilePath();
    for (;;) {
        const QString parent = QFileInfo(top).absolutePath();
        struct stat st {};
        if (parent == top || ::stat(enc(parent).constData(), &st) != 0 || st.st_dev != device)
            return top;
        top = parent;
    }
}

// freedesktop: $topdir/.Trash/$uid when $topdir/.Trash is a real folder (not
// a symlink) with the sticky bit, otherwise $topdir/.Trash-$uid.
QString topdirTrash(const QString &top)
{
    const QString uid = QString::number(::getuid());
    const QString dotTrash = QDir(top).filePath(QStringLiteral(".Trash"));
    struct stat st {};
    if (::lstat(enc(dotTrash).constData(), &st) == 0 && S_ISDIR(st.st_mode) && (st.st_mode & S_ISVTX))
        return dotTrash + QLatin1Char('/') + uid;
    return QDir(top).filePath(QStringLiteral(".Trash-") + uid);
}

FileOpResult noUsableTrash(const QString &item)
{
    return failure(FileOpError::NoUsableTrash,
                   tr("Could not move '%1' to the Trash: there is no usable Trash for this location. "
                      "PrimeEdit never deletes files permanently; use your file manager if you want "
                      "to delete it.").arg(nameOf(item)),
                   item);
}

// Step 5 (R2-3): canonical paths, so a symlinked or non-clean data home is
// not a false failure.
bool landedInTrash(const QString &trash, const QString &reported)
{
    const QString expected = QDir(trash + QStringLiteral("/files")).canonicalPath();
    const QString actual = QDir(QFileInfo(reported).absolutePath()).canonicalPath();
    return !expected.isEmpty() && expected == actual;
}

// The .trashinfo Qt wrote next to a stray <dir>/files/<name>, if it is
// provably this call's: a regular file named for the same unique name (Qt
// creates the pair with O_EXCL), changed since the call started, recording
// this item's path.
QString strayTrashInfo(const QString &item, const QString &reported, qint64 startedSecs)
{
    const QFileInfo rep(reported);
    if (rep.dir().dirName() != QLatin1String("files"))
        return QString();
    const QString info = QFileInfo(rep.absolutePath()).absolutePath() + QStringLiteral("/info/")
        + rep.fileName() + QStringLiteral(".trashinfo");
    struct stat st {};
    if (::lstat(enc(info).constData(), &st) != 0 || !S_ISREG(st.st_mode) || st.st_ctime < startedSecs)
        return QString();
    QFile file(info);
    if (!file.open(QIODevice::ReadOnly))
        return QString();
    const QByteArray pathLine = "Path=" + QUrl::toPercentEncoding(item, "/");
    return file.read(kTrashInfoMaxBytes).split('\n').contains(pathLine) ? info : QString();
}

// Step 5, the item is outside the Trash: put it back, then drop the
// metadata Qt wrote for it. Nothing else is ever removed.
FileOpResult putBack(const QString &item, const QString &reported, qint64 startedSecs)
{
    if (!FileOps::renameNoReplace(reported, item).ok) {
        return failure(FileOpError::TrashStranded,
                       tr("Could not move '%1' to the Trash, and it could not be put back. "
                          "It is now at '%2'.").arg(nameOf(item), reported),
                       reported);
    }
    QString message = tr("Could not move '%1' to the Trash: it did not reach the Trash, so it was "
                         "put back where it was. PrimeEdit never deletes files permanently.")
                          .arg(nameOf(item));
    const QString info = strayTrashInfo(item, reported, startedSecs);
    if (info.isEmpty() || !QFile::remove(info)) {  // C1-PERMITTED: the stray .trashinfo (spec 3.5 step 5)
        message += QLatin1Char(' ')
            + tr("A leftover Trash record may remain next to '%1'.").arg(QFileInfo(reported).absolutePath());
    }
    return failure(FileOpError::TrashMisplaced, message, item);
}

} // namespace

FileOpResult FileOps::validateName(const QString &name)
{
    const auto refuse = [](const QString &why) { return failure(FileOpError::InvalidName, why, QString()); };
    if (name.trimmed().isEmpty())
        return refuse(tr("A name cannot be empty or only spaces."));
    if (name == QLatin1String(".") || name == QLatin1String(".."))
        return refuse(tr("'.' and '..' cannot be used as names."));
    if (name.contains(QLatin1Char('/')) || name.contains(QChar(0)))
        return refuse(tr("A name cannot contain '/' or a NUL character."));
    const qsizetype bytes = name.toUtf8().size();
    if (bytes > kNameMaxBytes)
        return refuse(tr("A name can be at most 255 bytes long; this one is %1.").arg(bytes));
    return success(QString());
}

bool FileOps::isInsideRoot(const QString &root, const QString &path)
{
    if (root.isEmpty() || path.isEmpty())
        return false;
    const QString parent = QDir(QFileInfo(path).absolutePath()).canonicalPath();
    const QString base = QDir(root).canonicalPath();
    if (parent.isEmpty() || base.isEmpty())
        return false;
    if (parent == base)
        return true;
    return parent.startsWith(base.endsWith(QLatin1Char('/')) ? base : base + QLatin1Char('/'));
}

FileOpResult FileOps::createFile(const QString &path)
{
    const int fd = ::open(enc(path).constData(), O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0666);
    if (fd < 0)
        return systemFailure(errno, path, kCreateFailed, QString());
    ::close(fd);
    return success(path);
}

FileOpResult FileOps::createFolder(const QString &path)
{
    if (::mkdir(enc(path).constData(), 0777) != 0)
        return systemFailure(errno, path, kCreateFailed, QString());
    return success(path);
}

FileOpResult FileOps::renameNoReplace(const QString &from, const QString &to)
{
    if (hooks().beforeRename)
        hooks().beforeRename();
    const QByteArray src = enc(from);
    const QByteArray dst = enc(to);
    const long rc = ::syscall(SYS_renameat2, AT_FDCWD, src.constData(), AT_FDCWD, dst.constData(), RENAME_NOREPLACE);  // C1-PERMITTED: the only rename (C2)
    if (rc == 0)
        return success(to);
    const int err = errno;
    if (err == EINVAL) {
        return failure(FileOpError::RenameUnsupported,
                       tr("This file system cannot rename safely; rename it in your file manager."), from);
    }
    return systemFailure(err, err == EEXIST ? to : from, kRenameFailed, from);
}

QString FileOps::resolveTrash(const QString &path)
{
    struct stat item {};
    const QByteArray p = enc(path);
    const bool known = ::stat(p.constData(), &item) == 0 || ::lstat(p.constData(), &item) == 0;
    if (!known || onHomeDevice(item.st_dev)) {
        const QString data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
        return data.isEmpty() ? QString() : data + QStringLiteral("/Trash");
    }
    return topdirTrash(mountPointOf(path, item.st_dev));
}

FileOpResult FileOps::moveToTrash(const QString &path)
{
    const QString item = QFileInfo(path).absoluteFilePath();
    const QString trash = resolveTrash(item);
    if (!hooks().skipTrashPrecheck && !trashUsable(trash))
        return noUsableTrash(item);
    struct stat self {}, target {};
    if (::lstat(enc(item).constData(), &self) != 0) {
        return failure(FileOpError::SystemError, tr("Could not move '%1' to the Trash: %2.")
                           .arg(nameOf(item), QString::fromLocal8Bit(std::strerror(errno))), item);
    }
    if (::stat(enc(item).constData(), &target) != 0) {
        return failure(FileOpError::DanglingSymlink,
                       tr("'%1' is a link to a file that does not exist; it was not moved.").arg(nameOf(item)),
                       item);
    }
    if (qint64(self.st_dev) != trashDevice(trash))
        return noUsableTrash(item);
    const qint64 started = QDateTime::currentSecsSinceEpoch();
    QFile file(item);
    if (!file.moveToTrash()) {
        return failure(FileOpError::TrashFailed,
                       tr("Could not move '%1' to the Trash: %2.").arg(nameOf(item), file.errorString()), item);
    }
    // Absolute now, while the cwd is unchanged: Qt's cwd fallback reports
    // "./files/<name>", and a stranded item must be named exactly.
    const QString reported = QFileInfo(file.fileName()).absoluteFilePath();
    if (hooks().afterQtTrash)
        hooks().afterQtTrash(reported);
    if (landedInTrash(trash, reported))
        return success(reported);
    return putBack(item, reported, started);
}

EntryCount FileOps::countEntries(const QString &path, qint64 cap)
{
    EntryCount result;
    QDirIterator it(path, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) {
        if (result.count >= cap) {
            result.overCap = true;
            break;
        }
        it.next();
        ++result.count;
    }
    return result;
}

void FileOps::setTestHooks(const TestHooks &testHooks)
{
    hooks() = testHooks;
}
