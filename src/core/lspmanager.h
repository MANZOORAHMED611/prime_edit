#ifndef LSPMANAGER_H
#define LSPMANAGER_H

#include <QObject>
#include <QMap>
#include <QString>
#include "lspclient.h"

class LSPManager : public QObject
{
    Q_OBJECT

public:
    static LSPManager& instance();

    // The client for a language whose server is one per language (C, C++).
    LSPClient* clientForLanguage(const QString &language);
    // The client serving the document at filePath: per language, or, for a
    // server that runs project code, per language and project root (D3), so
    // a server is never shared between two projects.
    LSPClient* clientForDocument(const QString &language, const QString &filePath);

    // Check if language server is available
    bool hasServerForLanguage(const QString &language) const;

    // Files whose presence in a file's directory or a parent marks a project
    // for this language's server. Empty: the server starts for any file.
    QStringList projectMarkers(const QString &language) const;

    // D3: whether this language's server can run code from the project it
    // analyses, and so needs the user's trust in the project first. Every
    // language but C and C++ (clangd runs no project code by default).
    bool serverRunsProjectCode(const QString &language) const;
    // The project root of a file for this language's server: the nearest
    // directory, from the file's own up, holding one of the language's
    // project files, but never $HOME or /; with none, the file's directory.
    // What the user is asked to trust, and the server's workspace root.
    QString projectRoot(const QString &filePath, const QString &language) const;
    // The server's command as configured, or empty.
    QString serverCommand(const QString &language) const;

    // Start a language server
    void startServer(const QString &language, const QString &rootPath);
    // Starts the server for the document at filePath, unless it runs: rooted
    // at projectRoot for a server that runs project code, else at fallbackRoot.
    void startServerForDocument(const QString &language, const QString &filePath,
                                const QString &fallbackRoot);

    // Stop a language server
    void stopServer(const QString &language);

    // Stop all servers
    void stopAllServers();

signals:
    void serverStarted(const QString &language);
    void serverStopped(const QString &language);
    void serverError(const QString &language, const QString &error);
    // A running server stopped reading and was dropped; message is for the user.
    void serverDisconnected(const QString &language, const QString &message);
    // A server failed its initialize (LSPClient::initializeFailed); command
    // is the one configured for it.
    void serverInitializeFailed(const QString &language, const QString &command, const QString &message);

private:
    LSPManager();
    ~LSPManager() override;
    LSPManager(const LSPManager&) = delete;
    LSPManager& operator=(const LSPManager&) = delete;

    struct ServerConfig {
        QString command;
        QStringList args;
    };

    ServerConfig getServerConfig(const QString &language) const;
    QStringList projectFiles(const QString &language) const;
    QString clientKey(const QString &language, const QString &filePath) const;
    void startServerWithKey(const QString &key, const QString &language, const QString &rootPath);
    void stopClients(const QStringList &keys);

    // Keyed by lower-case language, or "<language>\n<project root>" (D3).
    QMap<QString, LSPClient*> m_clients;
};

#endif // LSPMANAGER_H
