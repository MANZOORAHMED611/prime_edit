#include "remoteconnection.h"
#include <QRegularExpression>
#include <QByteArray>
#include <QFileInfo>
#include <QDir>
#include <QFile>
#include <QHostAddress>


// ── Helpers ─────────────────────────────────────────────────────────

static QString shellQuote(const QString &s)
{
    QString quoted = s;
    quoted.replace("'", "'\\''");
    return "'" + quoted + "'";
}

static bool isIpv6Address(const QString &text)
{
    QHostAddress address;
    return address.setAddress(text) && address.protocol() == QAbstractSocket::IPv6Protocol;
}

// A DNS name, an IPv4 address or an ssh_config alias: dot-separated labels of
// letters, digits, '_' and inner '-'. Nothing else reaches ssh, so a host can
// never be read as an option, a user@ prefix or a :path suffix.
static bool isHostName(const QString &host)
{
    // anchoredPattern, not ^...$: "$" also matches before a final newline.
    static const QRegularExpression label(QRegularExpression::anchoredPattern(
        QStringLiteral("[A-Za-z0-9_]([A-Za-z0-9_-]{0,61}[A-Za-z0-9_])?")));
    const QString name = host.endsWith(QLatin1Char('.')) ? host.chopped(1) : host;
    if (name.isEmpty() || name.size() > 253)
        return false;
    const QStringList labels = name.split(QLatin1Char('.'));
    for (const QString &part : labels) {
        if (!label.match(part).hasMatch())
            return false;
    }
    return true;
}

static bool isUserName(const QString &user)
{
    if (user.isEmpty() || user.startsWith(QLatin1Char('-')))
        return false;
    for (const QChar c : user) {
        if (c.isSpace() || c.unicode() < 0x20 || c.unicode() == 0x7f
            || c == QLatin1Char('@') || c == QLatin1Char(':') || c == QLatin1Char('/'))
            return false;
    }
    return true;
}

// ── RemoteConnection ────────────────────────────────────────────────

RemoteConnection::RemoteConnection(QObject *parent)
    : QObject(parent)
{
}

RemoteConnection::~RemoteConnection() = default;

void RemoteConnection::setConnectionInfo(const ConnectionInfo &info)
{
    m_info = info;
}

RemoteConnection::ConnectionInfo RemoteConnection::connectionInfo() const
{
    return m_info;
}

// --- helper: common SSH options ----------------------------------------

QString RemoteConnection::sshHost(const QString &host)
{
    if (host.startsWith(QLatin1Char('[')) && host.endsWith(QLatin1Char(']')))
        return host.mid(1, host.size() - 2);
    return host;
}

QString RemoteConnection::validateConnectionInfo(const ConnectionInfo &info)
{
    const QString host = sshHost(info.host);
    const bool bracketed = host != info.host;
    if (info.host.isEmpty())
        return QStringLiteral("The host is empty.");
    if (bracketed ? !isIpv6Address(host) : !(isHostName(host) || isIpv6Address(host))) {
        return QStringLiteral("Invalid host \"%1\": use a host name, an IPv4 address "
                              "or an [IPv6] address.").arg(info.host);
    }
    if (!isUserName(info.username)) {
        return QStringLiteral("Invalid user name \"%1\": it must not be empty, start with "
                              "'-', or contain '@', ':', '/', spaces or control characters.")
            .arg(info.username);
    }
    if (info.port < 1 || info.port > 65535)
        return QStringLiteral("Invalid port %1: use a port from 1 to 65535.").arg(info.port);
    return QString();
}

bool RemoteConnection::checkConnectionInfo()
{
    const QString invalid = validateConnectionInfo(m_info);
    if (invalid.isEmpty())
        return true;
    emit connectionError(invalid);
    return false;
}

// The user goes in -l and the host is a separate argument after "--", so ssh
// never splits a user@host string; callers have validated both.
QStringList RemoteConnection::sshArgs(int connectTimeout) const
{
    QStringList args;
    args << "-o" << "StrictHostKeyChecking=yes"
         << "-o" << "BatchMode=yes"
         << "-o" << QStringLiteral("ConnectTimeout=%1").arg(connectTimeout)
         << "-T" << "-e" << "none"  // no tty and no escape character: stdin is file data
         << "-p" << QString::number(m_info.port);

    if (m_info.authMethod == "key" && !m_info.keyPath.isEmpty()) {
        args << "-i" << m_info.keyPath;
    }

    args << "-l" << m_info.username << "--" << sshHost(m_info.host);
    return args;
}

// --- testConnection (synchronous) ----------------------------------------

bool RemoteConnection::testConnection()
{
    const QString invalid = validateConnectionInfo(m_info);
    if (!invalid.isEmpty()) {
        emit connectionTestResult(false, invalid);
        return false;
    }

    QProcess proc;
    proc.start("ssh", sshArgs(5) << QStringLiteral("echo ok"));
    proc.waitForFinished(10000);

    bool ok = (proc.exitCode() == 0 &&
               proc.exitStatus() == QProcess::NormalExit);

    QString msg = ok
        ? QStringLiteral("Connected successfully")
        : QString::fromUtf8(proc.readAllStandardError()).trimmed();

    if (msg.isEmpty() && !ok) {
        msg = QStringLiteral("Connection failed (exit code %1)")
                  .arg(proc.exitCode());
    }

    emit connectionTestResult(ok, msg);
    return ok;
}

// --- listDirectory (async) -----------------------------------------------

// Lists with a POSIX sh loop instead of parsing `ls -l`, whose columns depend
// on the remote ls and its date format and whose names are ambiguous (spaces,
// "a -> b", -F suffixes). Each entry is "<type>/<name>\0": the type comes from
// test(1) on the link itself, and NUL is the one byte a name cannot contain.
// The directory is passed as $1, so it is quoted once, for the login shell.
static const char kListScript[] =
    "cd -- \"$1\" || exit 1; "
    "[ -r . ] || { echo \"cannot read directory\" >&2; exit 1; }; "
    "for f in * .*; do "
    "case \"$f\" in .|..) continue ;; esac; "
    "if [ -L \"$f\" ]; then if [ -d \"$f\" ]; then t=L; else t=l; fi; "
    "elif [ -d \"$f\" ]; then t=d; "
    "elif [ -e \"$f\" ]; then t=f; "
    "else continue; fi; "  // an unmatched glob pattern, not a file
    "printf \"%s/%s\\0\" \"$t\" \"$f\"; "
    "done";

static QStringList parseListing(const QByteArray &output)
{
    QStringList entries;
    const QList<QByteArray> records = output.split('\0');
    for (const QByteArray &record : records) {
        if (record.size() < 3 || record.at(1) != '/'
            || !QByteArrayLiteral("dflL").contains(record.at(0)))
            continue;
        entries << QString(QLatin1Char(record.at(0))) + QLatin1Char(':')
                       + QString::fromUtf8(record.mid(2));
    }
    return entries;
}

void RemoteConnection::listDirectory(const QString &remotePath)
{
    if (!checkConnectionInfo())
        return;

    auto *proc = new QProcess(this);
    const QString command = QStringLiteral("sh -c ") + shellQuote(QLatin1String(kListScript))
                            + QStringLiteral(" sh ") + shellQuote(remotePath);
    runSsh(proc, command, [this, proc, remotePath](bool ok, const QString &error) {
        if (!ok) {
            emit connectionError(
                QStringLiteral("Failed to list %1: %2").arg(remotePath, error));
            return;
        }
        emit directoryListed(parseListing(proc->readAllStandardOutput()));
    });
}

// --- transfers (async) ----------------------------------------------------
//
// Transfers stream the file through `ssh host cat`, not scp. scp's
// host:path argument is parsed differently by its two protocols: the legacy
// protocol hands the path to the remote shell (so it must be shell-quoted),
// while SFTP mode, the default from OpenSSH 9.0, takes it literally (so
// quoting breaks it). Which one runs depends on the local OpenSSH version and
// its configuration. With ssh the remote command is one argv element that
// sshd always gives to the login shell, so each path is quoted exactly once,
// for that shell, on every OpenSSH version.

void RemoteConnection::runSsh(QProcess *proc, const QString &remoteCommand,
                              const std::function<void(bool, const QString &)> &done)
{
    auto finish = [proc, done](bool ok, const QString &error) {
        done(ok, error);
        proc->deleteLater();
    };
    connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [proc, finish](int exitCode, QProcess::ExitStatus status) {
        const bool ok = status == QProcess::NormalExit && exitCode == 0;
        QString error = QString::fromUtf8(proc->readAllStandardError()).trimmed();
        if (!ok && error.isEmpty())
            error = QStringLiteral("ssh exited with code %1").arg(exitCode);
        finish(ok, error);
    });
    // A process that never starts emits no finished(); report it here instead.
    connect(proc, &QProcess::errorOccurred, this, [proc, finish](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            finish(false, QStringLiteral("could not run ssh: %1").arg(proc->errorString()));
    });
    proc->start(QStringLiteral("ssh"), sshArgs() << remoteCommand);
}

void RemoteConnection::downloadFile(const QString &remotePath,
                                    const QString &localPath)
{
    if (!checkConnectionInfo())
        return;

    QDir().mkpath(QFileInfo(localPath).absolutePath());
    auto *proc = new QProcess(this);
    proc->setStandardOutputFile(localPath, QIODevice::Truncate);
    runSsh(proc, QStringLiteral("cat -- ") + shellQuote(remotePath),
           [this, remotePath, localPath](bool ok, const QString &error) {
        if (ok) {
            emit fileDownloaded(localPath, remotePath);
            return;
        }
        QFile::remove(localPath);  // never leave a partial copy behind
        emit connectionError(
            QStringLiteral("Download failed for %1: %2").arg(remotePath, error));
    });
}

// The upload, run by the remote login shell as `sh -c <script> sh <path>
// <size>`, so the path is quoted once, for that shell, as in kListScript.
// 1. The bytes stream into a fresh temp file (mktemp, 0600): beside the
//    target, so it is on the same filesystem, or in $TMPDIR when that
//    directory is not writable (a writable file in a read-only directory).
// 2. Its size must equal what was sent. A dropped connection closes the
//    command's stdin, so `cat` sees end of file and exits 0 with a short
//    copy; the byte count is what catches that.
// 3. Only then is the target rewritten in place from the complete temp file,
//    as `cat > path` did before, so it keeps its owner, group, mode, ACLs
//    and hard links, a symlink stays a symlink, and a new file gets the
//    umask's default mode. The temp file is removed on every exit path.
// A failure before step 3 leaves the target untouched. Step 3 is a local
// copy on the remote host: only a remote-side error there (disk full,
// quota) can still leave the target short, as any in-place write can.
static const char kUploadScript[] =
    "t=$1; n=$2; "
    "case $t in /*) ;; *) t=./$t ;; esac; "  // a leading '-' never reaches mktemp as an option
    "d=${t%/*}/; b=${t##*/}; "
    "tmp=$(mktemp \"$d.$b.pe-XXXXXX\" 2>/dev/null) "
    "|| tmp=$(mktemp \"${TMPDIR:-/tmp}/prime-edit-upload.XXXXXX\") "
    "|| { echo \"cannot create a temporary file for the upload\" >&2; exit 1; }; "
    "trap 'rm -f -- \"$tmp\"' EXIT; trap 'exit 1' HUP INT TERM PIPE; "
    "cat > \"$tmp\" || exit 1; "
    "s=$(wc -c < \"$tmp\") || exit 1; "
    "[ $s -eq \"$n\" ] || { echo \"upload incomplete: $s of $n bytes arrived;"
    " the remote file was not changed\" >&2; exit 1; }; "
    "cat -- \"$tmp\" > \"$t\" || exit 1; exit 0";

void RemoteConnection::uploadFile(const QString &localPath,
                                  const QString &remotePath)
{
    if (!checkConnectionInfo())
        return;

    auto *proc = new QProcess(this);
    proc->setStandardInputFile(localPath);
    const QString size = QString::number(QFileInfo(localPath).size());
    const QString command = QStringLiteral("sh -c ") + shellQuote(QLatin1String(kUploadScript))
                            + QStringLiteral(" sh ") + shellQuote(remotePath) + QLatin1Char(' ') + size;
    runSsh(proc, command, [this, remotePath](bool ok, const QString &error) {
        if (ok) {
            emit fileUploaded(remotePath);
            return;
        }
        emit connectionError(
            QStringLiteral("Upload failed for %1: %2").arg(remotePath, error));
    });
}

// --- Saved-connection persistence via QSettings --------------------------

QVector<RemoteConnection::ConnectionInfo> RemoteConnection::savedConnections()
{
    QVector<ConnectionInfo> list;
    QSettings settings;
    int count = settings.beginReadArray("RemoteConnections");
    for (int i = 0; i < count; ++i) {
        settings.setArrayIndex(i);
        ConnectionInfo ci;
        ci.name       = settings.value("name").toString();
        ci.host       = settings.value("host").toString();
        ci.port       = settings.value("port", 22).toInt();
        ci.username   = settings.value("username").toString();
        ci.authMethod = settings.value("authMethod", "key").toString();
        ci.keyPath    = settings.value("keyPath").toString();
        ci.lastPath   = settings.value("lastPath", "/").toString();
        list.append(ci);
    }
    settings.endArray();
    return list;
}

void RemoteConnection::saveConnection(const ConnectionInfo &info)
{
    QVector<ConnectionInfo> all = savedConnections();

    // Update existing or append
    bool found = false;
    for (auto &ci : all) {
        if (ci.name == info.name) {
            ci = info;
            found = true;
            break;
        }
    }
    if (!found) {
        all.append(info);
    }

    QSettings settings;
    settings.beginWriteArray("RemoteConnections", all.size());
    for (int i = 0; i < all.size(); ++i) {
        settings.setArrayIndex(i);
        settings.setValue("name",       all[i].name);
        settings.setValue("host",       all[i].host);
        settings.setValue("port",       all[i].port);
        settings.setValue("username",   all[i].username);
        settings.setValue("authMethod", all[i].authMethod);
        settings.setValue("keyPath",    all[i].keyPath);
        settings.setValue("lastPath",   all[i].lastPath);
    }
    settings.endArray();
}

void RemoteConnection::removeConnection(const QString &name)
{
    QVector<ConnectionInfo> all = savedConnections();
    QVector<ConnectionInfo> filtered;
    for (const auto &ci : all) {
        if (ci.name != name) {
            filtered.append(ci);
        }
    }

    QSettings settings;
    settings.beginWriteArray("RemoteConnections", filtered.size());
    for (int i = 0; i < filtered.size(); ++i) {
        settings.setArrayIndex(i);
        settings.setValue("name",       filtered[i].name);
        settings.setValue("host",       filtered[i].host);
        settings.setValue("port",       filtered[i].port);
        settings.setValue("username",   filtered[i].username);
        settings.setValue("authMethod", filtered[i].authMethod);
        settings.setValue("keyPath",    filtered[i].keyPath);
        settings.setValue("lastPath",   filtered[i].lastPath);
    }
    settings.endArray();
}
