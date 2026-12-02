#ifndef FILEOPS_H
#define FILEOPS_H

#include <QString>
#include <QtGlobal>

#include <functional>

// File operations for the folder pane (spec 2026-12-02-folder-pane-stage2,
// sections 3.2 to 3.5). Plain functions: no QObject, no UI types, so each is
// tested on its own. None of them deletes or replaces a user's file (C1):
// creation and rename go through system calls that refuse an existing entry,
// and a trash either reaches the desktop Trash or puts the item back.
//
// Callers check isInsideRoot() before any operation (C3); these functions do
// not know the root.

// What went wrong, decided by FileOps' own checks and the errno of its own
// system calls, never from errno after a Qt call (Qt leaves it unreliable).
enum class FileOpError {
    None,
    InvalidName,        // validateName refused the name
    AlreadyExists,      // EEXIST: an entry of that name exists (C2)
    RenameUnsupported,  // renameat2 EINVAL: no safe rename on this file system
    NoUsableTrash,      // no usable Trash, or the item is on another device
    DanglingSymlink,    // a link whose target does not exist
    TrashFailed,        // QFile::moveToTrash returned false; nothing changed
    TrashMisplaced,     // Qt put the item outside the Trash; it was put back
    TrashStranded,      // ...and putting it back failed; finalPath is where it is
    SystemError,        // any other errno, reported with its strerror text
};

// ok is true only on success. message is user-facing plain text, empty on
// success. finalPath is where the item is after the call: the new path on
// success, the trashed location after a trash, the stranded location for
// TrashStranded, empty for a refused name or a failed create, otherwise the
// item's unchanged path.
struct FileOpResult {
    bool ok = false;
    FileOpError kind = FileOpError::None;
    QString message;
    QString finalPath;
};

// countEntries: count is at most the cap; overCap says more entries exist.
struct EntryCount {
    qint64 count = 0;
    bool overCap = false;
};

namespace FileOps {

// The folder count's cap (spec 3.5, R1-12): "more than 10 000 items".
constexpr qint64 kEntryCountCap = 10000;

// Name rules of spec 3.3: not empty or only whitespace, not "." or "..", no
// '/' or NUL, at most 255 bytes of UTF-8. Leading and trailing whitespace is
// kept. On refusal, message is the reason to show under the dialog's field.
FileOpResult validateName(const QString &name);

// True when the item's parent folder, resolved, is the root or below it on
// whole path components. The item itself is not resolved, so a link inside
// the root that points outside passes. False when either folder no longer
// exists (its canonical path is empty).
bool isInsideRoot(const QString &root, const QString &path);

// open(O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0666), then close: never
// replaces an entry, a dangling symlink included.
FileOpResult createFile(const QString &path);

// mkdir(0777), subject to the umask.
FileOpResult createFolder(const QString &path);

// renameat2(RENAME_NOREPLACE) through syscall(). EEXIST and EINVAL refuse;
// there is no fallback to rename(2). A symlink is renamed as the link.
FileOpResult renameNoReplace(const QString &from, const QString &to);

// The Trash Qt 6.2.4 uses for this item (freedesktop algorithm): on HOME's
// device, the home Trash in QStandardPaths::GenericDataLocation (that is
// $XDG_DATA_HOME/Trash, default ~/.local/share/Trash); otherwise, below the
// item's mount point $topdir, $topdir/.Trash/$uid when $topdir/.Trash is a real
// sticky folder, else $topdir/.Trash-$uid. Only computes; creates nothing.
QString resolveTrash(const QString &path);

// Spec 3.5 steps 1-5: resolve the Trash, refuse when it is unusable, refuse a
// dangling link or an item on another device than the Trash, call
// QFile::moveToTrash(), and check that the item really landed in
// <trash>/files. If Qt put it elsewhere it is moved back with
// renameNoReplace and the stray .trashinfo that call wrote is removed (the one
// permitted removal); if the move back fails, the message names where it is.
FileOpResult moveToTrash(const QString &path);

// Entries below a folder: AllEntries | Hidden | System, recursive, symlinked
// folders counted but not followed. Stops once cap entries are counted.
EntryCount countEntries(const QString &path, qint64 cap = kEntryCountCap);

// Tests only. A default-constructed value restores normal behaviour.
struct TestHooks {
    // >= 0: treat this as HOME's device id when resolving the Trash.
    qint64 homeDevice = -1;
    // Non-empty: the item's mount point ($topdir) instead of walking up.
    QString mountPoint;
    // Skip step 2's check, so Qt's own fallback (R1-1) runs and reports a
    // fileName() outside the Trash; the postcondition must then catch it.
    bool skipTrashPrecheck = false;
    // Runs after QFile::moveToTrash returned true, before the postcondition.
    std::function<void(const QString &reportedPath)> afterQtTrash;
    // Runs right before the renameat2 call (a target created in between).
    std::function<void()> beforeRename;
};
void setTestHooks(const TestHooks &hooks);

} // namespace FileOps

#endif // FILEOPS_H
