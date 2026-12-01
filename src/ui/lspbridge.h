#ifndef LSPBRIDGE_H
#define LSPBRIDGE_H

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QVector>

#include "core/lspclient.h"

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

private slots:
    void onTextChanged();
    void onRenameResult(const QJsonObject &workspaceEdit);
    void onRenameFailed(const QString &message);
    void onServerStarted(const QString &language);

private:
    QString fileUri(Editor *editor) const;
    QString languageId(Editor *editor) const;
    QString rootPath() const;
    void trackDocument(Document *doc, LSPClient *client);
    Editor *editorForPath(const QString &path) const;
    void attachEditor(Editor *editor, LSPClient *client);

    // Rename Symbol (lspbridge_rename.cpp): one target per file.
    struct RenameTarget {
        QString path;
        Editor *editor = nullptr;  // null until a file that was not open is opened
        QVector<LspTextEdit> edits;
    };
    bool addRenameTarget(const LspDocumentEdit &edit, const LSPClient *client,
                         QVector<RenameTarget> *targets, QString *error);
    bool planRename(const QVector<LspDocumentEdit> &edits, const LSPClient *client,
                    QVector<RenameTarget> *targets, QString *error);
    bool openRenameTargets(QVector<RenameTarget> *targets, QString *error);
    int applyRenameTargets(const QVector<RenameTarget> &targets, QString *error);

    MainWindow *m_mainWindow;
    QTimer m_changeTimer;
    Editor *m_activeEditor = nullptr;
    QHash<const Document *, QPointer<LSPClient>> m_documentClients;
};

#endif // LSPBRIDGE_H
