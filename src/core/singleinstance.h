#ifndef SINGLEINSTANCE_H
#define SINGLEINSTANCE_H

#include <QList>
#include <QObject>
#include <QStringList>
#include <memory>

#include "openoptions.h"

class QLocalServer;
class QThread;
class QLocalSocket;
class QLockFile;

// One writer per profile (spec 3 D4). The first launch holds a QLockFile at
// AppDataLocation/instance.lock for its lifetime and listens on a per-profile
// local socket; a later launch forwards its files there and exits.
//
// Protocol: the client sends one line {"v":1,"files":[absolute paths],
// "goto":<int or null>,"column":<int>,"position":<int>,"language":<string>,
// "readOnly":<bool>} and the holder answers {"ack":true} after queueing the
// opens. The last four are optional and sent only when set: a holder built
// before them ignores unknown keys and still opens the files at the line.
// Lives in prime-edit-core so the suites can link it.
class SingleInstance : public QObject
{
    Q_OBJECT

public:
    explicit SingleInstance(QObject *parent = nullptr);
    ~SingleInstance() override;

    // $XDG_RUNTIME_DIR/prime-edit-<first 16 hex of SHA-1(AppDataLocation)>.sock,
    // or AppDataLocation/instance.sock without XDG_RUNTIME_DIR. When that
    // path does not fit a socket address (107 bytes), /tmp/prime-edit-<uid>/
    // <same 16 hex>.sock, the directory 0700 and owned by this user.
    static QString serverName();
    // Tests only: the directory holding prime-edit-<uid>; empty restores /tmp.
    static void setFallbackSocketDirForTest(const QString &base);
    static QString lockPath();

    // Takes the profile lock without waiting. False means another instance
    // holds it (a crashed holder's lock is recovered by QLockFile).
    bool acquire();
    // Removes a stale socket left by a crashed holder, then listens on a
    // server thread of its own. Call once.
    bool listen();
    // Stops acking: called on aboutToQuit, so a launch made while the app
    // shuts down is told it could not reach this instance.
    void stopListening();

    // Client side, before any event loop: blocks at most connectMs to connect
    // and ackMs for the ack. A line < 1 is sent as null. True on ack.
    static bool forward(const QStringList &absoluteFiles, const OpenOptions &options,
                        int connectMs = 2000, int ackMs = 5000);
    static bool forward(const QStringList &absoluteFiles, int gotoLine,
                        int connectMs = 2000, int ackMs = 5000);
    // As forward, saying why it failed. Unreachable: nothing was delivered.
    // NoAck: the request was sent but not acknowledged in time; the holder
    // may be busy and still open the files later.
    enum class ForwardResult { Acked, Unreachable, NoAck };
    static ForwardResult forwardRequest(const QStringList &absoluteFiles, const OpenOptions &options,
                                        int connectMs = 2000, int ackMs = 5000);

signals:
    // Emitted once per forwarded launch; options.line is 0 when none was given.
    void openRequested(const QStringList &files, const OpenOptions &options);

protected:
    void connectNotify(const QMetaMethod &signal) override;

private:
    // A forward acked before anything is connected to openRequested (startup
    // is still restoring, and a dialog may run the event loop) is held here and
    // delivered once a receiver connects, so an acked open is never dropped.
    struct PendingOpen {
        QStringList files;
        OpenOptions options;
    };
    QList<PendingOpen> m_pending;

    void deliver(const QStringList &files, const OpenOptions &options);
    void flushPending();
    void acceptConnections(QLocalServer *server);
    void handleRequest(QLocalSocket *socket);

    std::unique_ptr<QLockFile> m_lock;
    std::unique_ptr<QThread> m_serverThread;
    QObject *m_serverContext = nullptr;  // lives on m_serverThread
};

#endif // SINGLEINSTANCE_H
