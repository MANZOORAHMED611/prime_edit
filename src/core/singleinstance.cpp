#include "singleinstance.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QMetaMethod>
#include <QStandardPaths>
#include <QThread>

#include <cstdlib>
#include <utility>

#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace {

// A request is one short JSON line; anything larger is not ours.
constexpr qint64 kMaxRequestBytes = 1024 * 1024;

QString appDataDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
}

// Where the short private socket directory is made; tests point it elsewhere.
QString &fallbackBase()
{
    static QString base = QStringLiteral("/tmp");
    return base;
}

// First 16 hex digits of SHA-1(AppDataLocation): one name per profile.
QString profileHash()
{
    const QByteArray hash = QCryptographicHash::hash(appDataDir().toUtf8(), QCryptographicHash::Sha1).toHex();
    return QString::fromLatin1(hash.left(16));
}

// A Unix socket path must fit sun_path with its terminating NUL.
bool fitsSunPath(const QString &path)
{
    return size_t(QFile::encodeName(path).size()) < sizeof(sockaddr_un::sun_path);
}

// A real directory (not a symlink) owned by this user; a group or other bit
// is cleared. A shared /tmp is sticky, so no one else can swap a directory we
// own.
bool isOwnPrivateDir(const QByteArray &path)
{
    struct stat st {};
    if (::lstat(path.constData(), &st) != 0 || !S_ISDIR(st.st_mode) || st.st_uid != ::geteuid())
        return false;
    return (st.st_mode & 077) == 0 || ::chmod(path.constData(), 0700) == 0;
}

// <base>/prime-edit-<uid>: the predictable short fallback directory.
QString shortDirName()
{
    return fallbackBase() + QStringLiteral("/prime-edit-") + QString::number(::geteuid());
}

// Our <dir>-XXXXXX directories (real, owned by us, 0700), by name.
QStringList randomisedDirs(const QString &dir)
{
    const QDir base(fallbackBase());
    const QStringList names = base.entryList({QFileInfo(dir).fileName() + QStringLiteral("-??????")},
                                             QDir::Dirs | QDir::NoSymLinks | QDir::NoDotAndDotDot, QDir::Name);
    QStringList dirs;
    for (const QString &name : names) {
        const QString candidate = base.absoluteFilePath(name);
        if (isOwnPrivateDir(QFile::encodeName(candidate)))
            dirs << candidate;
    }
    return dirs;
}

// The first of them, the one a holder listens in. Empty if there is none.
QString firstRandomisedDir(const QString &dir)
{
    const QStringList dirs = randomisedDirs(dir);
    return dirs.isEmpty() ? QString() : dirs.first();
}

// <base>/prime-edit-<uid>, made 0700 if missing and used when it is our own
// private directory. Anyone can take that predictable name first on a shared
// /tmp (another user's directory, a symlink), which turned single instance
// off. Then a mkdtemp directory beside it is used, which no one can take
// first; launches agree on the first of ours by name. Empty if none can be made.
QString privateShortDir()
{
    const QString dir = shortDirName();
    const QByteArray path = QFile::encodeName(dir);
    ::mkdir(path.constData(), 0700);
    if (isOwnPrivateDir(path))
        return dir;
    const QString found = firstRandomisedDir(dir);
    if (!found.isEmpty())
        return found;
    QByteArray randomised = path + "-XXXXXX";
    if (!::mkdtemp(randomised.data()))
        return QString();
    return firstRandomisedDir(dir);  // a concurrent launch may have made an earlier one
}

// The sockets a forward tries, in order: serverName(), then, when that lies in
// a randomised directory, the same socket in each other one of ours. Two
// launches racing past a squatted fallback can each make a directory; the
// holder then listens in its own, which need not sort first.
QStringList forwardTargets()
{
    const QString name = SingleInstance::serverName();
    QStringList targets{name};
    const QString dir = shortDirName();
    if (!name.startsWith(dir + QLatin1Char('-')))
        return targets;
    const QString socketFile = QFileInfo(name).fileName();
    for (const QString &other : randomisedDirs(dir)) {
        const QString target = other + QLatin1Char('/') + socketFile;
        if (target != name)
            targets << target;
    }
    return targets;
}

// Connects to the first target that answers. A missing socket fails at once.
bool connectToHolder(QLocalSocket &socket, int connectMs)
{
    for (const QString &target : forwardTargets()) {
        socket.connectToServer(target);
        if (socket.waitForConnected(connectMs))
            return true;
        socket.abort();
    }
    return false;
}

QByteArray requestLine(const QStringList &files, const OpenOptions &options)
{
    QJsonObject message;
    message["v"] = 1;
    message["files"] = QJsonArray::fromStringList(files);
    message["goto"] = options.line > 0 ? QJsonValue(options.line) : QJsonValue(QJsonValue::Null);
    if (options.column > 0) message["column"] = options.column;
    if (options.position >= 0) message["position"] = options.position;
    if (!options.language.isEmpty()) message["language"] = options.language;
    if (options.readOnly) message["readOnly"] = true;
    return QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n';
}

// Values of the wrong type or range count as absent, as on the command line.
OpenOptions optionsFrom(const QJsonObject &message)
{
    OpenOptions options;
    options.line = qMax(0, message["goto"].toInt(0));
    options.column = qMax(0, message["column"].toInt(0));
    options.position = qMax(-1, message["position"].toInt(-1));
    options.language = message["language"].toString();
    options.readOnly = message["readOnly"].toBool(false);
    return options;
}

// Reads one newline-terminated line within the remaining time budget.
QByteArray readLine(QLocalSocket &socket, int timeoutMs)
{
    QElapsedTimer timer;
    timer.start();
    while (!socket.canReadLine()) {
        const qint64 remaining = timeoutMs - timer.elapsed();
        if (remaining <= 0 || !socket.waitForReadyRead(int(remaining))) {
            return QByteArray();
        }
    }
    return socket.readLine();
}

} // namespace

SingleInstance::SingleInstance(QObject *parent)
    : QObject(parent)
{
}

// The server thread is stopped first: its handlers post to this object, and
// its finished signal deletes the server's context in that thread.
SingleInstance::~SingleInstance()
{
    if (m_serverThread) {
        m_serverThread->quit();
        m_serverThread->wait();
    }
}

QString SingleInstance::serverName()
{
    // Per user and per profile: a scratch HOME can never reach the live
    // editor, and another user cannot claim the name first.
    const QString runtimeDir = qEnvironmentVariable("XDG_RUNTIME_DIR");
    const QString preferred = runtimeDir.isEmpty()
        ? appDataDir() + QStringLiteral("/instance.sock")
        : runtimeDir + QStringLiteral("/prime-edit-") + profileHash() + QStringLiteral(".sock");
    if (fitsSunPath(preferred))
        return preferred;
    // Too long to listen on (a long $HOME or runtime dir): single instance
    // would be off. A short private directory keeps it on.
    const QString dir = privateShortDir();
    return dir.isEmpty() ? preferred : dir + QLatin1Char('/') + profileHash() + QStringLiteral(".sock");
}

void SingleInstance::setFallbackSocketDirForTest(const QString &base)
{
    fallbackBase() = base.isEmpty() ? QStringLiteral("/tmp") : base;
}

QString SingleInstance::lockPath()
{
    return appDataDir() + QStringLiteral("/instance.lock");
}

bool SingleInstance::acquire()
{
    QDir().mkpath(appDataDir());
    m_lock = std::make_unique<QLockFile>(lockPath());
    // Default 30 s stale time. Checked on Qt 6.2.4: a live holder is never
    // treated as stale, and a SIGKILLed holder's lock is recovered.
    return m_lock->tryLock(0);
}

// The server runs on its own thread so a forwarded launch is acked even while
// the main thread is busy restoring the session (restore runs before the event
// loop starts and can outlast the client's 5 s ack timeout). Requests are
// posted to this object's thread, where deliver() holds them until a receiver
// connects.
bool SingleInstance::listen()
{
    const QString name = serverName();
    m_serverThread = std::make_unique<QThread>();
    m_serverThread->setObjectName(QStringLiteral("SingleInstanceServer"));
    auto *context = new QObject;
    m_serverContext = context;
    context->moveToThread(m_serverThread.get());
    connect(m_serverThread.get(), &QThread::finished, context, &QObject::deleteLater);
    m_serverThread->start();
    bool listening = false;
    QMetaObject::invokeMethod(context, [this, context, name, &listening]() {
        QLocalServer::removeServer(name);
        auto *server = new QLocalServer(context);
        server->setSocketOptions(QLocalServer::UserAccessOption);
        connect(server, &QLocalServer::newConnection, context, [this, server]() {
            acceptConnections(server);
        });
        listening = server->listen(name);
    }, Qt::BlockingQueuedConnection);
    // After the event loop ends nothing would open an acked request, so a
    // launch from then on must get Unreachable instead of an ack.
    if (QCoreApplication *app = QCoreApplication::instance()) {
        connect(app, &QCoreApplication::aboutToQuit, this, &SingleInstance::stopListening);
    }
    return listening;
}

// Closes the server on its thread and waits: forwards that connect after this
// returns report Unreachable. A client already connected that sends its line
// in the same few milliseconds can still be acked (and the open lost); the
// window is narrowed, not closed.
void SingleInstance::stopListening()
{
    if (!m_serverContext || !m_serverThread->isRunning())
        return;
    QObject *context = m_serverContext;
    QMetaObject::invokeMethod(context, [context]() {
        for (QLocalServer *server : context->findChildren<QLocalServer *>())
            server->close();
    }, Qt::BlockingQueuedConnection);
}

// Runs on the server thread.
void SingleInstance::acceptConnections(QLocalServer *server)
{
    while (QLocalSocket *socket = server->nextPendingConnection()) {
        connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
        connect(socket, &QLocalSocket::readyRead, socket, [this, socket]() {
            handleRequest(socket);
        });
    }
}

// Runs on the server thread: it reads and acks, and touches no state of this
// object; the open is posted to this object's own thread.
void SingleInstance::handleRequest(QLocalSocket *socket)
{
    if (!socket->canReadLine()) {
        if (socket->bytesAvailable() > kMaxRequestBytes) {
            socket->abort();
        }
        return;
    }
    const QJsonObject message = QJsonDocument::fromJson(socket->readLine()).object();
    if (message["v"].toInt() != 1) {
        socket->disconnectFromServer();
        return;
    }
    QStringList files;
    for (const QJsonValue &value : message["files"].toArray()) {
        if (QDir::isAbsolutePath(value.toString())) {
            files.append(value.toString());
        }
    }
    const OpenOptions options = optionsFrom(message);
    QMetaObject::invokeMethod(this, [this, files, options]() { deliver(files, options); },
                              Qt::QueuedConnection);
    socket->write("{\"ack\":true}\n");
    socket->flush();
    socket->disconnectFromServer();
}

void SingleInstance::deliver(const QStringList &files, const OpenOptions &options)
{
    // While earlier requests are still held, a newer one waits behind them
    // (their flush is queued), so launches open in the order they came.
    if (m_pending.isEmpty() && isSignalConnected(QMetaMethod::fromSignal(&SingleInstance::openRequested))) {
        emit openRequested(files, options);
        return;
    }
    m_pending.append({files, options});
}

void SingleInstance::connectNotify(const QMetaMethod &signal)
{
    QObject::connectNotify(signal);
    if (signal == QMetaMethod::fromSignal(&SingleInstance::openRequested)
        && !m_pending.isEmpty()) {
        // Deferred: connectNotify runs inside connect().
        QMetaObject::invokeMethod(this, &SingleInstance::flushPending, Qt::QueuedConnection);
    }
}

void SingleInstance::flushPending()
{
    const QList<PendingOpen> pending = std::exchange(m_pending, {});
    for (const PendingOpen &open : pending) {
        emit openRequested(open.files, open.options);
    }
}

bool SingleInstance::forward(const QStringList &absoluteFiles, int gotoLine,
                             int connectMs, int ackMs)
{
    OpenOptions options;
    options.line = gotoLine;
    return forward(absoluteFiles, options, connectMs, ackMs);
}

bool SingleInstance::forward(const QStringList &absoluteFiles, const OpenOptions &options,
                             int connectMs, int ackMs)
{
    return forwardRequest(absoluteFiles, options, connectMs, ackMs) == ForwardResult::Acked;
}

SingleInstance::ForwardResult SingleInstance::forwardRequest(const QStringList &absoluteFiles,
                                                             const OpenOptions &options,
                                                             int connectMs, int ackMs)
{
    QLocalSocket socket;
    if (!connectToHolder(socket, connectMs)) {
        return ForwardResult::Unreachable;
    }
    QElapsedTimer timer;
    timer.start();
    socket.write(requestLine(absoluteFiles, options));
    if (!socket.waitForBytesWritten(ackMs)) {
        return ForwardResult::Unreachable;
    }
    const int remaining = ackMs - int(timer.elapsed());
    const QJsonObject reply = QJsonDocument::fromJson(readLine(socket, remaining)).object();
    // Sent but not acknowledged: the holder may be busy and open it later.
    return reply["ack"].toBool() ? ForwardResult::Acked : ForwardResult::NoAck;
}
