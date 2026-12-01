#ifndef FILEUTILS_H
#define FILEUTILS_H

#include <QString>
#include <QStringList>

namespace FileUtils {

// File information
QString fileName(const QString &path);
QString fileExtension(const QString &path);
QString fileBaseName(const QString &path);
QString directory(const QString &path);

// File type detection
QString mimeType(const QString &path);
bool isBinary(const QString &path);
bool isTextFile(const QString &path);

// Path utilities
QString absolutePath(const QString &path);
QString relativePath(const QString &path, const QString &base);
QString joinPath(const QString &base, const QString &relative);
bool exists(const QString &path);
bool isReadable(const QString &path);
bool isWritable(const QString &path);

// File filters
QString allFilesFilter();
QString textFilesFilter();
QString sourceFilesFilter();
QString combinedFilter();

// Backup
QString createBackup(const QString &path);
bool restoreBackup(const QString &backupPath, const QString &originalPath);

// Persistence files (spec D10)
// Writes through QSaveFile: the previous content survives any failed write or
// data sync, and the call returns false. Every caller writes PrimeEdit's own
// config or data, so the result is always mode 0600 (C4), whatever the umask
// or the replaced file's mode.
bool writeFileAtomic(const QString &path, const QByteArray &bytes);
// Private storage (C4). Creates the missing directories of `path` with mode
// 0700, then clears the group and other bits of `path` itself if it is ours.
// A directory already stricter than 0700 is never widened.
bool ensurePrivateDir(const QString &path);
// Clears the group and other bits of an existing file we own. No-op otherwise.
void tightenPrivateFile(const QString &path);
// Copies an unparsable file to "<path>.corrupt-<yyyyMMdd-hhmmss>" and leaves
// the original in place. Returns the copy's path, or empty if it failed.
QString preserveCorruptCopy(const QString &path);
// fsync on the directory itself, so renames inside it reach the disk.
bool fsyncDirectory(const QString &path);
// The unsaved-draft cache directory (AppDataLocation/sessions/unsaved). Its
// siblings (.new, .old, .corrupt, .recovered) are derived from this path.
QString unsavedCacheBase();

}

#endif // FILEUTILS_H
