#ifndef LSPBRIDGE_H
#define LSPBRIDGE_H

#include <QHash>
#include <QJsonObject>
#include <QPair>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QVector>

#include "core/lspclient.h"
#include "core/textbuffer.h"

class MainWindow;
class Editor;
class Document;

class LSPBridge : public QObject
{
    Q_OBJECT
public:
    explicit LSPBridge(MainWindow *mainWindow, QObject *parent = nullptr);

    void onEditorOpened(Editor *editor);
    void onEditorClosed(Editor *editor);
    void onEditorChanged(Editor *editor);
    void onEditorSaved(Editor *editor);

    LSPClient *clientForEditor(Editor *editor);

    // Tests only: rename snapshots still waiting for the server's answer.
    Q_INVOKABLE int pendingRenameCountForTest() const { return int(m_renameSnapshots.size()); }
    // Tests only: the root a server that is not per project would get now.
    Q_INVOKABLE QString rootPathForTest() const { return rootPath(); }

private slots:
    void onTextChanged();
    void onRenameRequested(int requestId);
    void onRenameResult(const QJsonObject &workspaceEdit, int requestId);
    void onRenameFailed(const QString &message, int requestId);
    void onApplyEditRequested(const QJsonValue &id, const QJsonObject &workspaceEdit);
    void onClientDisconnected();
    void onClientDestroyed(QObject *client);
    void onServerStarted(const QString &language);
    void onDocumentLanguageChanged();

private:
    QString fileUri(Editor *editor) const;
    QString languageId(Editor *editor) const;
    QString rootPath() const;
    void trackDocument(Document *doc, LSPClient *client);
    Editor *editorForPath(const QString &path) const;
    void attachEditor(Editor *editor, LSPClient *client);

    // Rename Symbol (lspbridge_rename.cpp). When a rename is sent, every
    // open document's buffer and change count are recorded by path,
    // whichever server tracks it, so a target edited while the server works
    // is refused. Kept per request: several renames can be in flight.
    // A default one (no buffer) never matches: its document counts as changed.
    struct DocumentGeneration {
        QPointer<TextBuffer> buffer;
        quint64 changes = 0;
    };
    using RenameSnapshot = QHash<QString, DocumentGeneration>;
    struct RenameTarget {
        QString path;
        Editor *editor = nullptr;  // null until a file that was not open is opened
        QVector<LspTextEdit> edits;
    };
    struct RenameRequest {
        const LSPClient *client = nullptr;
        RenameSnapshot snapshot;
        QVector<RenameTarget> targets;
    };
    bool changedSinceRequest(const RenameSnapshot &snapshot, const QString &path) const;
    bool addRenameTarget(const LspDocumentEdit &edit, RenameRequest *request, QString *error);
    bool planRename(const QVector<LspDocumentEdit> &edits, RenameRequest *request, QString *error);
    bool openRenameTargets(QVector<RenameTarget> *targets, QString *error);
    int applyRenameTargets(const QVector<RenameTarget> &targets, QString *error);
    // Rename Symbol's and workspace/applyEdit's core: parse, check, open,
    // apply, all or nothing, then back to the tab it started in. Returns the
    // edit count, or -1 with *error set and nothing changed.
    int applyWorkspaceEdit(const QJsonObject &workspaceEdit, RenameRequest *request, QString *error);
    RenameSnapshot applyEditSnapshot(const LSPClient *client) const;
    void listenTo(LSPClient *client);

    // Project trust (lspbridge_trust.cpp).
    bool serverAllowed(const Document *doc) const;
    bool serverAllowedOrAsk(const Document *doc);
    void askTrust(const QString &root, const QString &command);
    void onTrustAnswered(const QString &root, bool trusted);
    QSet<QString> m_declinedRoots;  // this session only
    QSet<QString> m_askingTrust;    // a box is open for these
    QSet<QString> m_reportedInitFailures;  // server commands, this session

    MainWindow *m_mainWindow;
    QTimer m_changeTimer;
    // Guarded: it is refreshed only on tab changes and opens, so closing
    // another pane's current tab can delete it while it is still recorded.
    QPointer<Editor> m_activeEditor;
    QHash<const Document *, QPointer<LSPClient>> m_documentClients;
    // (client, request id). The client as a plain QObject: compared after it
    // is destroyed, never cast.
    QHash<QPair<const QObject *, int>, RenameSnapshot> m_renameSnapshots;
    void forgetRenamesOf(const QObject *client);
};

#endif // LSPBRIDGE_H
