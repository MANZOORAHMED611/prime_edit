#include "fileutils.h"
#include <QFileInfo>
#include <QDir>
#include <QFile>
#include <QMimeDatabase>
#include <QDateTime>
#include <QSaveFile>
#include <QStandardPaths>

#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace FileUtils {

QString fileName(const QString &path)
{
    return QFileInfo(path).fileName();
}

QString directory(const QString &path)
{
    return QFileInfo(path).absolutePath();
}

QString mimeType(const QString &path)
{
    QMimeDatabase db;
    return db.mimeTypeForFile(path).name();
}

bool isBinary(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }

    // Read first 8KB and check for null bytes
    QByteArray data = file.read(8192);
    file.close();

    return data.contains('\0');
}

QString absolutePath(const QString &path)
{
    return QFileInfo(path).absoluteFilePath();
}

bool exists(const QString &path)
{
    return QFileInfo::exists(path);
}

bool isReadable(const QString &path)
{
    return QFileInfo(path).isReadable();
}

bool isWritable(const QString &path)
{
    QFileInfo info(path);
    if (info.exists()) {
        return info.isWritable();
    }
    // Check if directory is writable
    return QFileInfo(info.absolutePath()).isWritable();
}

QString allFilesFilter()
{
    return QObject::tr("All Files (*)");
}

QString textFilesFilter()
{
    return QObject::tr("Text Files (*.txt *.text *.log *.md *.markdown *.rst *.csv *.json *.xml *.yaml *.yml *.toml *.ini *.cfg *.conf)");
}

QString sourceFilesFilter()
{
    return QObject::tr("Source Files (*.cpp *.c *.h *.hpp *.cc *.cxx *.py *.js *.ts *.jsx *.tsx *.java *.rs *.go *.rb *.php *.cs *.swift *.kt *.scala *.dart *.lua *.sh *.bash *.sql *.html *.css *.scss)");
}

QString combinedFilter()
{
    return allFilesFilter() + ";;" + textFilesFilter() + ";;" + sourceFilesFilter();
}

bool writeFileAtomic(const QString &path, const QByteArray &bytes)
{
    // Unbuffered and synced here, as in Document::writeAtomic: a buffered
    // QSaveFile commits a temp file truncated by a failed write(2), and Qt's
    // commit() ignores a failed fdatasync (spec P1.12).
    // QSaveFile gives its temp file the replaced file's mode, or 0666 & ~umask;
    // narrowed here before any byte is written, so the content is never
    // readable by others, and the rename keeps 0600.
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Unbuffered)) {
        return false;
    }
    if (::fchmod(file.handle(), S_IRUSR | S_IWUSR) != 0) {
        file.cancelWriting();
        return false;
    }
    if (file.write(bytes) != bytes.size() || ::fdatasync(file.handle()) != 0) {
        file.cancelWriting();
        return false;
    }
    return file.commit();
}

namespace {

// Clears the group and other bits of `path` when we own it.
void clearGroupOtherBits(const QByteArray &path)
{
    struct stat st;
    if (::stat(path.constData(), &st) == 0 && st.st_uid == ::getuid()
        && (st.st_mode & (S_IRWXG | S_IRWXO)) != 0) {
        ::chmod(path.constData(), st.st_mode & 07700);
    }
}

} // namespace

bool ensurePrivateDir(const QString &path)
{
    const QString target = QDir::cleanPath(QDir(path).absolutePath());
    QStringList missing;
    for (QString dir = target; !QFileInfo::exists(dir);) {
        missing.prepend(dir);
        const QString parent = QFileInfo(dir).absolutePath();
        if (parent == dir) {
            break;
        }
        dir = parent;
    }
    for (const QString &dir : missing) {
        if (::mkdir(QFile::encodeName(dir).constData(), S_IRWXU) != 0 && errno != EEXIST) {
            return false;
        }
    }
    if (!QFileInfo(target).isDir()) {
        return false;
    }
    clearGroupOtherBits(QFile::encodeName(target));
    return true;
}

void tightenPrivateFile(const QString &path)
{
    clearGroupOtherBits(QFile::encodeName(path));
}

QString preserveCorruptCopy(const QString &path)
{
    const QString copy = path + QStringLiteral(".corrupt-")
        + QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-hhmmss"));
    // A copy made earlier in the same second is kept, never overwritten.
    if (QFile::exists(copy) || QFile::copy(path, copy)) {
        return copy;
    }
    return QString();
}

bool fsyncDirectory(const QString &path)
{
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_DIRECTORY);
    if (fd < 0) {
        return false;
    }
    const bool synced = ::fsync(fd) == 0;
    ::close(fd);
    return synced;
}

QString unsavedCacheBase()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
           + QStringLiteral("/sessions/unsaved");
}

QByteArray escapeRawFeff(QByteArray json)
{
    return json.replace(QByteArrayLiteral("\xEF\xBB\xBF"), QByteArrayLiteral("\\ufeff"));
}

QByteArray prepareJsonForParse(QByteArray bytes)
{
    if (bytes.startsWith(QByteArrayLiteral("\xEF\xBB\xBF")))
        bytes.remove(0, 3);
    return escapeRawFeff(bytes);
}

}
