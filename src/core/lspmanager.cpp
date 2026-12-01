#include "lspmanager.h"
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QStandardPaths>

LSPManager::LSPManager()
{
}

LSPManager::~LSPManager()
{
    stopAllServers();
}

LSPManager& LSPManager::instance()
{
    static LSPManager instance;
    return instance;
}

LSPClient* LSPManager::clientForLanguage(const QString &language)
{
    QString lang = language.toLower();

    if (m_clients.contains(lang)) {
        return m_clients[lang];
    }

    return nullptr;
}

bool LSPManager::hasServerForLanguage(const QString &language) const
{
    QString lang = language.toLower();

    // Check user config first
    QString configPath = QStandardPaths::writableLocation(
        QStandardPaths::AppConfigLocation) + "/lsp-servers.json";
    QFile configFile(configPath);
    if (configFile.open(QIODevice::ReadOnly)) {
        QJsonDocument doc = QJsonDocument::fromJson(configFile.readAll());
        QJsonObject obj = doc.object();
        if (obj.contains(lang)) return true;
    }

    // Check hardcoded defaults
    if (lang == "python" || lang == "py") return true;
    if (lang == "c++" || lang == "cpp" || lang == "c") return true;
    if (lang == "javascript" || lang == "js" || lang == "typescript" || lang == "ts") return true;
    if (lang == "rust") return true;
    if (lang == "go") return true;

    return false;
}

void LSPManager::startServer(const QString &language, const QString &rootPath)
{
    QString lang = language.toLower();

    // Don't start if already running. A client whose server exited, crashed
    // or never started is replaced, and freed: deleteLater, because this can
    // run from one of its own signals.
    if (LSPClient *existing = m_clients.value(lang)) {
        if (existing->isRunning()) {
            return;
        }
        m_clients.remove(lang);
        disconnect(existing, nullptr, this, nullptr);
        existing->shutdown();
        existing->deleteLater();
    }

    ServerConfig config = getServerConfig(lang);
    if (config.command.isEmpty()) {
        emit serverError(language, "No LSP server configured for " + language);
        return;
    }

    LSPClient *client = new LSPClient(config.command, config.args, this);
    m_clients[lang] = client;

    connect(client, &LSPClient::initialized, this, [this, lang]() {
        emit serverStarted(lang);
    });

    connect(client, &LSPClient::errorOccurred, this, [this, lang](const QString &error) {
        emit serverError(lang, error);
    });

    connect(client, &LSPClient::disconnected, this, [this, lang](const QString &message) {
        emit serverDisconnected(lang, message);
    });

    client->initialize(rootPath);
}

void LSPManager::stopServer(const QString &language)
{
    QString lang = language.toLower();

    if (m_clients.contains(lang)) {
        LSPClient *client = m_clients.take(lang);
        if (client) {
            client->shutdown();
            client->deleteLater();
        }
        emit serverStopped(lang);
    }
}

void LSPManager::stopAllServers()
{
    QStringList languages = m_clients.keys();
    for (const QString &lang : languages) {
        stopServer(lang);
    }
}

// Owner decision (Mohammed, 2026-11-29): a C++ server starts only inside a
// project, because clangd fills a loose file with false errors. The list is
// clangd 14's own lookup, tried in each directory from the file's up to the
// root. It applies to the language whichever server command runs, including a
// user's lsp-servers.json entry. Other servers keep no list and start anywhere.
QStringList LSPManager::projectMarkers(const QString &language) const
{
    QString lang = language.toLower();
    if (lang == "c++" || lang == "cpp" || lang == "c") {
        return QStringList{"compile_commands.json", "build/compile_commands.json",
                           "compile_flags.txt"};
    }
    return QStringList();
}

// D3 (Batch D): rust-analyzer runs build scripts and proc macros; gopls runs
// the go command, which can fetch and run a toolchain; pylsp's Jedi runs the
// project's own virtualenv interpreter and its plugins load project
// configuration; typescript-language-server loads TypeScript and tsserver
// plugins from the project's node_modules. A user's lsp-servers.json server
// for any other language is unknown, so it is asked about too. clangd runs no
// project code by default (--query-driver is opt-in), so C and C++ are not.
bool LSPManager::serverRunsProjectCode(const QString &language) const
{
    const QString lang = language.toLower();
    return lang != QLatin1String("c") && lang != QLatin1String("c++") && lang != QLatin1String("cpp");
}

QStringList LSPManager::trustRootMarkers(const QString &language) const
{
    const QString lang = language.toLower();
    if (lang == "rust") return QStringList{"Cargo.toml"};
    if (lang == "go") return QStringList{"go.work", "go.mod"};
    if (lang == "python" || lang == "py")
        return QStringList{"pyproject.toml", "setup.py", "setup.cfg"};
    if (lang == "javascript" || lang == "js" || lang == "typescript" || lang == "ts")
        return QStringList{"package.json", "tsconfig.json", "jsconfig.json"};
    return QStringList();
}

QString LSPManager::serverCommand(const QString &language) const
{
    return getServerConfig(language).command;
}

LSPManager::ServerConfig LSPManager::getServerConfig(const QString &language) const
{
    ServerConfig config;
    QString lang = language.toLower();

    // Try user config first
    QString configPath = QStandardPaths::writableLocation(
        QStandardPaths::AppConfigLocation) + "/lsp-servers.json";
    QFile configFile(configPath);
    if (configFile.open(QIODevice::ReadOnly)) {
        QJsonDocument doc = QJsonDocument::fromJson(configFile.readAll());
        QJsonObject obj = doc.object();
        if (obj.contains(lang)) {
            QJsonObject serverObj = obj[lang].toObject();
            config.command = serverObj["command"].toString();
            QJsonArray argsArray = serverObj["args"].toArray();
            for (const QJsonValue &v : argsArray) {
                config.args.append(v.toString());
            }
            if (!config.command.isEmpty()) return config;
        }
    }

    // Fall back to hardcoded defaults
    if (lang == "python" || lang == "py") {
        // Python Language Server (pylsp)
        config.command = "pylsp";
        config.args = QStringList();
    } else if (lang == "c++" || lang == "cpp" || lang == "c") {
        // Clangd for C/C++
        config.command = "clangd";
        config.args = QStringList{"--background-index"};
    } else if (lang == "javascript" || lang == "js" || lang == "typescript" || lang == "ts") {
        // TypeScript Language Server
        config.command = "typescript-language-server";
        config.args = QStringList{"--stdio"};
    } else if (lang == "rust") {
        // Rust Analyzer
        config.command = "rust-analyzer";
        config.args = QStringList();
    } else if (lang == "go") {
        // Go Language Server (gopls)
        config.command = "gopls";
        config.args = QStringList();
    }

    return config;
}
