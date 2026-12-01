#ifndef LSPBRIDGE_H
#define LSPBRIDGE_H

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QTimer>

class MainWindow;
class Editor;
class LSPClient;
class Document;
struct LspDocumentEdit;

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

private:
    QString fileUri(Editor *editor) const;
    QString languageId(Editor *editor) const;
    QString rootPath() const;
    void trackDocument(Document *doc, LSPClient *client);
    Editor *editorForPath(const QString &path) const;
    bool resolveEditTargets(const QVector<LspDocumentEdit> &edits, const LSPClient *client,
                            QVector<Editor *> *targets, QString *error);
    int applyWorkspaceEdit(const QVector<LspDocumentEdit> &edits, const QVector<Editor *> &targets,
                           QString *error);

    MainWindow *m_mainWindow;
    QTimer m_changeTimer;
    Editor *m_activeEditor = nullptr;
    QHash<const Document *, QPointer<LSPClient>> m_documentClients;
};

#endif // LSPBRIDGE_H
