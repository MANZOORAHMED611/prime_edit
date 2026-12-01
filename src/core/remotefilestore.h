#ifndef REMOTEFILESTORE_H
#define REMOTEFILESTORE_H

#include <QString>
#include <QTemporaryDir>

/**
 * Local copies of remote files for one editor session. They live in a private
 * directory ($TMPDIR/prime-edit-remote-XXXXXX, mode 0700, random name), each
 * in its own numbered 0700 subdirectory so the copy keeps the remote basename
 * (tab title, syntax by extension) without two copies ever colliding. The
 * whole directory is removed when the store is destroyed.
 */
class RemoteFileStore
{
public:
    RemoteFileStore();

    bool isValid() const;
    QString path() const;

    /** A new, unused local path ending in remotePath's basename, or empty. */
    QString newLocalPath(const QString &remotePath);

    /** Deletes a copy made by newLocalPath() and its subdirectory. */
    void removeLocalCopy(const QString &localPath);

private:
    QTemporaryDir m_dir;
    int m_next = 0;
};

#endif // REMOTEFILESTORE_H
