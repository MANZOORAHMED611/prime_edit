#ifndef REMOTEFILESTORE_H
#define REMOTEFILESTORE_H

#include <QString>
#include <QStringList>
#include <QTemporaryDir>

/**
 * Local copies of remote files for one editor session. They live in a private
 * directory ($TMPDIR/prime-edit-remote-XXXXXX, mode 0700, random name), each
 * in its own numbered 0700 subdirectory so the copy keeps the remote basename
 * (tab title, syntax by extension) without two copies ever colliding.
 *
 * A copy saved locally but not yet confirmed on the host is "unsynced": a
 * marker "<n>.unsynced" beside its subdirectory <n> names the upload target. Unsynced copies
 * are never deleted. preserveUnsynced() moves them to keptRoot(), a lasting
 * 0700 directory under the app data dir, and the destructor does the same
 * before the session directory is removed. The store holds an flock on the
 * directory's ".owner" for its lifetime, so a later session can tell a
 * crashed one (lock free) from a live one.
 */
class RemoteFileStore
{
public:
    /** Unsynced copies: moved to keptRoot(), or still at their old path. */
    struct KeepResult {
        QStringList kept;
        QStringList notMoved;
    };

    RemoteFileStore();
    ~RemoteFileStore();

    RemoteFileStore(const RemoteFileStore &) = delete;
    RemoteFileStore &operator=(const RemoteFileStore &) = delete;

    bool isValid() const;
    QString path() const;

    /** A new, unused local path ending in remotePath's basename, or empty. */
    QString newLocalPath(const QString &remotePath);

    /** Deletes a copy made by newLocalPath() and its subdirectory. */
    void removeLocalCopy(const QString &localPath);

    /** Marks a copy as holding data the host lacks; target names where it goes. */
    void setUnsynced(const QString &localPath, const QString &target);
    /** Clears the mark once the host has the copy's content. */
    void setSynced(const QString &localPath);

    /** Moves every unsynced copy to keptRoot(). */
    KeepResult preserveUnsynced();

    /** Where unsynced copies are kept: <app data>/unsynced-remote-copies. */
    static QString keptRoot();

    /**
     * Startup sweep of session directories left in $TMPDIR by a crashed
     * PrimeEdit: only real 0700 directories of this user whose .owner lock
     * nobody holds. Their unsynced copies are kept as by preserveUnsynced();
     * the directory is then deleted unless something could not be moved.
     */
    static KeepResult recoverLeftovers();

private:
    bool owns(const QString &localPath) const;

    QTemporaryDir m_dir;
    int m_next = 0;
    int m_ownerFd = -1;  // holds the .owner lock while this session lives
};

#endif // REMOTEFILESTORE_H
