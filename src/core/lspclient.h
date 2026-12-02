#ifndef LSPCLIENT_H
#define LSPCLIENT_H

#include <QObject>
#include <QProcess>
#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <QJsonObject>
#include <QJsonDocument>
#include <QString>
#include <QHash>
#include <QMap>
#include <QVector>
#include <QPointer>
#include <map>
#include <memory>

#include "lspchangetracker.h"

class Document;

struct CompletionItem {
    QString label;
    QString detail;
    QString documentation;
    int kind;  // CompletionItemKind from LSP spec
};

struct Diagnostic {
    int line;
    int character;
    int endLine;
    int endCharacter;
    QString message;
    int severity;  // 1=Error, 2=Warning, 3=Info, 4=Hint
};

struct Location {
    QString uri;
    int line;
    int character;
};

// One TextEdit of a WorkspaceEdit: replace [start, end) with newText.
// Lines from 0, characters in UTF-16 code units (LSP's default encoding).
struct LspTextEdit {
    int startLine = 0;
    int startChar = 0;
    int endLine = 0;
    int endChar = 0;
    QString newText;
};

// The edits a WorkspaceEdit makes to one document. version is the document
// version the edits were computed against, or -1 when the server gave none.
struct LspDocumentEdit {
    QString uri;
    int version = -1;
    QVector<LspTextEdit> edits;
    // From documentChanges, whose entries apply in sequence: a second entry
    // for the same document is relative to the first's result.
    bool sequential = false;
};

// capabilities.textDocumentSync from the initialize result (spec 3.8.1):
// 2 incremental, 1 full, 0 or absent sends no didChange.
enum class LspSyncKind { None, Full, Incremental };
// textDocumentSync.save: whether didSave is sent, and with the text.
enum class LspSaveKind { None, Plain, WithText };

class LSPClient : public QObject
{
    Q_OBJECT

public:
    explicit LSPClient(const QString &serverCommand, const QStringList &args, QObject *parent = nullptr);
    ~LSPClient() override;

    // Lifecycle
    void initialize(const QString &rootPath);
    // Asks the server to exit and waits up to kShutdownWaitMs, then kills it.
    void shutdown();
    // shutdown() in two halves, so several servers can be stopped against
    // one deadline: beginShutdown sends shutdown and exit, finishShutdown
    // waits until the deadline and kills a server still running.
    void beginShutdown();
    void finishShutdown(const QDeadlineTimer &deadline);
    static constexpr int kShutdownWaitMs = 2000;

    // Document synchronization
    void didOpen(const QString &uri, const QString &languageId, const QString &text);
    void didChange(const QString &uri, const QString &text);  // Full sync
    void didChange(const QString &uri, const QVector<LspContentChange> &changes);
    void didClose(const QString &uri);
    void didSave(const QString &uri);

    // Tracked documents (spec 3.8.1). openDocument sends didOpen and starts
    // recording the document's edits; it refuses LargeFile documents, whose
    // buffer is not the file. A load resends the whole text; destroying the
    // document sends didClose. flushChanges sends every tracked document's
    // pending edits as the server's sync kind asks. Every textDocument/
    // request flushes first, so its position matches the server's text.
    bool openDocument(Document *doc, const QString &uri, const QString &languageId);
    const LspChangeTracker *trackerFor(const Document *doc) const;
    // closeDocument sends didClose and stops tracking; saveDocument sends
    // didSave as the server asked (see parseSaveKind), after the pending
    // edits, reopening the document first when its URI changed (Save As).
    void closeDocument(const Document *doc);
    void saveDocument(Document *doc, const QString &uri, const QString &languageId);
    void flushChanges();

    LspSyncKind syncKind() const { return m_syncKind; }
    static LspSyncKind parseSyncKind(const QJsonObject &serverCapabilities);
    static LspSaveKind parseSaveKind(const QJsonObject &serverCapabilities);
    // A WorkspaceEdit's text edits per document: documentChanges when present
    // (the spec prefers it), else changes. False, with *error set, when it
    // holds a resource operation (create, rename, delete file), which the
    // editor does not apply, so the caller can refuse the whole edit.
    static bool parseWorkspaceEdit(const QJsonObject &workspaceEdit, QVector<LspDocumentEdit> *out,
                                   QString *error);
    // The version last sent for an open document (-1 if not open here),
    // looked up by local path, never by a server's spelling of the URI.
    int versionForPath(const QString &path) const;
    // The answer to a workspace/applyEdit request (applyEditRequested): sent
    // exactly once per request, with failureReason when not applied.
    void replyToApplyEdit(const QJsonValue &id, bool applied, const QString &failureReason);
    static QJsonObject didChangeParams(const QString &uri, int version,
                                       const QVector<LspContentChange> &changes);

    // Language features
    void completion(const QString &uri, int line, int character);
    void hover(const QString &uri, int line, int character);
    void gotoDefinition(const QString &uri, int line, int character);
    void references(const QString &uri, int line, int character);
    // Emits renameRequested(id) once the request is sent; its answer comes
    // as renameResult or renameFailed with the same id.
    void rename(const QString &uri, int line, int character,
                const QString &newName);

    // A local path as a percent-encoded file URI, and back (empty when the
    // URI is not a local file). Every URI sent or received goes through these.
    static QString uriFromPath(const QString &path);
    static QString pathFromUri(const QString &uri);

    bool isInitialized() const { return m_initialized; }
    bool isRunning() const;

    // A server is taken to have stopped reading, and is disconnected, when
    // more than kMaxPendingWrite bytes wait for it and it has taken none for
    // kWriteStallMs. Both are needed: a burst (several large didOpens on a
    // restart) can pass the cap for a moment while the server reads on, and
    // a server that is merely slow moves the buffer along.
    // The check runs only when a message is written, so the real bound on
    // pending bytes is: what was pending when the server last took bytes,
    // plus everything written in the next kWriteStallMs, plus the one
    // message that triggers the check (and up to kMaxPendingWrite while it
    // is under the cap). A deaf server that is sent nothing more is never
    // dropped, but its buffer does not grow either.
    static constexpr qint64 kMaxPendingWrite = 128 * 1024 * 1024;
    static constexpr int kWriteStallMs = 5000;
    // Tests only: a smaller cap and stall; 0 or less restores the default.
    static void setPendingWriteLimitForTest(qint64 bytes, int stallMs = 0);

signals:
    void initialized();
    void shutdownComplete();
    void completionResult(const QVector<CompletionItem> &items);
    void hoverResult(const QString &content);
    void definitionResult(const Location &location);
    void referencesResult(const QVector<Location> &locations);
    void diagnosticsPublished(const QString &uri, const QVector<Diagnostic> &diagnostics);
    // requestId pairs each answer with its renameRequested, so a caller can
    // keep what it recorded per request (several may be in flight).
    void renameRequested(int requestId);
    void renameResult(const QJsonObject &workspaceEdit, int requestId);
    // The server answered textDocument/rename with an error; its message.
    void renameFailed(const QString &message, int requestId);
    // The server asked for this WorkspaceEdit to be applied. A receiver must
    // answer with replyToApplyEdit(id, ...); with none, the client refuses it.
    void applyEditRequested(const QJsonValue &id, const QJsonObject &workspaceEdit);
    void errorOccurred(const QString &error);
    // The server stopped reading and was killed; message is for the user.
    void disconnected(const QString &message);
    // The server answered initialize with an error or exited before
    // answering; it was stopped. message is for the user.
    void initializeFailed(const QString &message);

private slots:
    void onReadyRead();
    void onProcessError(QProcess::ProcessError error);
    void onProcessFinished(int exitCode);
    void onReadyReadStderr();

private:
    int sendRequest(const QString &method, const QJsonObject &params);  // the request id
    void sendNotification(const QString &method, const QJsonObject &params);
    bool takeMessage();
    void processMessage(const QJsonObject &message);
    void handleResponse(const QJsonObject &response);
    void handleServerRequest(const QJsonValue &id, const QString &method, const QJsonValue &params);
    void handleNotification(const QString &method, const QJsonObject &params);

    QJsonObject parseMessage(const QByteArray &data);
    void writeMessage(const QJsonObject &message);
    void dropUnresponsiveServer();
    static qint64 s_maxPendingWrite;
    static int s_writeStallMs;
    QElapsedTimer m_lastWriteProgress;  // restarted when the server takes bytes
    int sendPositionRequest(const QString &method, const QString &uri, int line, int character,
                             QJsonObject params = QJsonObject());
    void handleInitializeResult(const QJsonObject &result);
    void failInitialize(const QString &reason);
    static QVector<CompletionItem> parseCompletionItems(const QJsonValue &result);
    static Location parseLocation(const QJsonObject &location);

    struct OpenDocument {
        QPointer<Document> doc;
        QString uri;
        std::unique_ptr<LspChangeTracker> tracker;
    };
    void onBufferReplaced(Document *doc);
    void forgetDocument(const Document *doc);
    void flushDocument(OpenDocument &open);

    QProcess *m_process;
    QString m_serverCommand;
    QStringList m_serverArgs;

    int m_nextId;
    bool m_initialized;
    bool m_initializing = false;  // initialize sent, not yet answered
    QByteArray m_stderrTail;      // the server's last stderr bytes
    QString m_rootPath;

    QByteArray m_buffer;
    QMap<int, QString> m_pendingRequests;  // id -> method
    QMap<QString, int> m_documentVersions;  // uri -> version counter
    LspSyncKind m_syncKind = LspSyncKind::None;
    LspSaveKind m_saveKind = LspSaveKind::None;
    std::map<const Document *, OpenDocument> m_openDocuments;
    const OpenDocument *openDocumentForPath(const QString &path) const;
};

#endif // LSPCLIENT_H
