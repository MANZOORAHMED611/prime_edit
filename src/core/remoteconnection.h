#ifndef REMOTECONNECTION_H
#define REMOTECONNECTION_H

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QProcess>
#include <QSettings>
#include <QTemporaryDir>

#include <functional>

/**
 * Remote file operations using the ssh command-line tool.
 *
 * All async file operations run via QProcess and emit signals on completion.
 * Supports key-based and password-less SSH authentication (relies on
 * ssh-agent or key files configured in ~/.ssh/config).
 */
class RemoteConnection : public QObject
{
    Q_OBJECT

public:
    struct ConnectionInfo {
        QString name;
        QString host;
        int port = 22;
        QString username;
        QString authMethod;  // "key" or "password"
        QString keyPath;     // path to SSH private key
        QString lastPath;    // last browsed remote path
    };

    explicit RemoteConnection(QObject *parent = nullptr);
    ~RemoteConnection() override;

    void setConnectionInfo(const ConnectionInfo &info);
    ConnectionInfo connectionInfo() const;

    /**
     * Synchronous connection test.
     * Runs `ssh -o ConnectTimeout=5 user@host echo ok` and returns true
     * if the exit code is 0. Blocks for up to 10 seconds.
     */
    bool testConnection();

    /**
     * List a remote directory asynchronously.
     * Emits directoryListed() with one entry per name (hidden ones included,
     * "." and ".." not), prefixed "d:" directory, "f:" file, "l:" symlink to
     * a non-directory or a dangling one, "L:" symlink to a directory. The
     * name after the prefix is exact: links are not resolved into it.
     */
    void listDirectory(const QString &remotePath);

    /**
     * Download a remote file (streamed with `ssh host cat`).
     * Emits fileDownloaded() on success or connectionError() on failure.
     */
    void downloadFile(const QString &remotePath, const QString &localPath);

    /**
     * Upload a local file to a remote path (streamed with `ssh host 'cat > path'`).
     * Emits fileUploaded() on success or connectionError() on failure.
     */
    void uploadFile(const QString &localPath, const QString &remotePath);

    /**
     * Empty when info can be used, otherwise a message naming the bad field.
     * Host: a host name, IPv4 address, [IPv6] or bare IPv6 address. User: not
     * empty, no leading '-', no '@', ':', '/', whitespace or control chars.
     * Port: 1-65535.
     */
    static QString validateConnectionInfo(const ConnectionInfo &info);

    // --- Saved connection persistence via QSettings ---
    static QVector<ConnectionInfo> savedConnections();
    static void saveConnection(const ConnectionInfo &info);
    static void removeConnection(const QString &name);

signals:
    void directoryListed(const QStringList &entries);
    void fileDownloaded(const QString &localPath, const QString &remotePath);
    void fileUploaded(const QString &remotePath);
    void connectionError(const QString &error);
    void connectionTestResult(bool success, const QString &message);

private:
    ConnectionInfo m_info;

    /** Build base ssh argument list: -o opts -p PORT -i KEY -l USER -- HOST */
    QStringList sshArgs(int connectTimeout = 10) const;

    /** The host as ssh takes it: an [IPv6] address loses its brackets. */
    static QString sshHost(const QString &host);

    /** validateConnectionInfo(m_info); emits connectionError when invalid. */
    bool checkConnectionInfo();

    /** Run `ssh ... remoteCommand` with proc; done(ok, error) is called once. */
    void runSsh(QProcess *proc, const QString &remoteCommand,
                const std::function<void(bool, const QString &)> &done);
};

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

#endif // REMOTECONNECTION_H
