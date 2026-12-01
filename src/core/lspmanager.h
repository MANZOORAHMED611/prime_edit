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

    // Get or create LSP client for language
    LSPClient* clientForLanguage(const QString &language);

    // Check if language server is available
    bool hasServerForLanguage(const QString &language) const;

    // Files whose presence in a file's directory or a parent marks a project
    // for this language's server. Empty: the server starts for any file.
    QStringList projectMarkers(const QString &language) const;

    // D3: whether this language's server can run code from the project it
    // analyses, and so needs the user's trust in the project first. Every
    // language but C and C++ (clangd runs no project code by default).
    bool serverRunsProjectCode(const QString &language) const;
    // Files that mark the root of a project in this language: the nearest
    // directory holding one is what the user is asked to trust.
    QStringList trustRootMarkers(const QString &language) const;
    // The server's command as configured, or empty.
    QString serverCommand(const QString &language) const;

    // Start a language server
    void startServer(const QString &language, const QString &rootPath);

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

    QMap<QString, LSPClient*> m_clients;
};

#endif // LSPMANAGER_H
