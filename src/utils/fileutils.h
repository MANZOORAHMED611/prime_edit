#ifndef FILEUTILS_H
#define FILEUTILS_H

#include <QByteArray>
#include <QString>
#include <QStringList>

namespace FileUtils {

// File information
QString fileName(const QString &path);
QString directory(const QString &path);

// File type detection
QString mimeType(const QString &path);
bool isBinary(const QString &path);

// Path utilities
QString absolutePath(const QString &path);
bool exists(const QString &path);
bool isReadable(const QString &path);
bool isWritable(const QString &path);

// File filters
QString allFilesFilter();
QString textFilesFilter();
QString sourceFilesFilter();
QString combinedFilter();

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

// U+FEFF in stored JSON (spec 2026-12-02-restore-safety-remote-and-feff.md,
// R2). Qt 6.2's QJsonDocument::fromJson drops a raw U+FEFF at the start of a
// string that holds no escape; the escape \ufeff is the same JSON value and
// always survives. In UTF-8, EF BB BF only encodes U+FEFF, and in toJson()
// output it can only sit inside a string, so replacing it changes no structure.
// Replaces every raw EF BB BF with the six bytes \ufeff.
QByteArray escapeRawFeff(QByteArray json);
// For stored JSON before parsing: removes a leading file BOM (\ufeff outside
// a string would be invalid JSON), then escapes the remaining raw U+FEFF.
QByteArray prepareJsonForParse(QByteArray bytes);

}

#endif // FILEUTILS_H
