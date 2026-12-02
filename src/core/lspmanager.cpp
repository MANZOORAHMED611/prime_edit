#include "lspmanager.h"
#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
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

QString LSPManager::clientKey(const QString &language, const QString &filePath) const
{
    const QString lang = language.toLower();
    return serverRunsProjectCode(lang) ? lang + QLatin1Char('\n') + projectRoot(filePath, lang) : lang;
}

LSPClient* LSPManager::clientForDocument(const QString &language, const QString &filePath)
{
    return m_clients.value(clientKey(language, filePath));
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
    startServerWithKey(language.toLower(), language, rootPath);
}

void LSPManager::startServerForDocument(const QString &language, const QString &filePath,
                                        const QString &fallbackRoot)
{
    const bool perProject = serverRunsProjectCode(language);
    startServerWithKey(clientKey(language, filePath), language,
                       perProject ? projectRoot(filePath, language) : fallbackRoot);
}

void LSPManager::startServerWithKey(const QString &key, const QString &language, const QString &rootPath)
{
    QString lang = language.toLower();

    // Don't start if already running. A client whose server exited, crashed
    // or never started is replaced, and freed: deleteLater, because this can
    // run from one of its own signals.
    if (LSPClient *existing = m_clients.value(key)) {
        if (existing->isRunning()) {
            return;
        }
        m_clients.remove(key);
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
    m_clients[key] = client;

    connect(client, &LSPClient::initialized, this, [this, lang]() {
        emit serverStarted(lang);
    });

    connect(client, &LSPClient::errorOccurred, this, [this, lang](const QString &error) {
        emit serverError(lang, error);
    });

    connect(client, &LSPClient::disconnected, this, [this, lang](const QString &message) {
        emit serverDisconnected(lang, message);
    });

    connect(client, &LSPClient::initializeFailed, this,
            [this, lang, command = config.command](const QString &message) {
        emit serverInitializeFailed(lang, command, message);
    });

    client->initialize(rootPath);
}

// Every server of the language: the one per language, or one per project.
void LSPManager::stopServer(const QString &language)
{
    const QString lang = language.toLower();
    QStringList keys;
    for (const QString &key : m_clients.keys()) {
        if (key == lang || key.startsWith(lang + QLatin1Char('\n')))
            keys << key;
    }
    stopClients(keys);
}

void LSPManager::stopAllServers()
{
    stopClients(m_clients.keys());
}

// Each server is asked to exit first, then all are waited for against one
// shared deadline and the ones still running are killed: an unresponsive
// server costs kShutdownWaitMs once, not once per server.
void LSPManager::stopClients(const QStringList &keys)
{
    QList<LSPClient *> clients;
    QStringList languages;
    for (const QString &key : keys) {
        if (LSPClient *client = m_clients.take(key))
            clients << client;
        languages << key.section(QLatin1Char('\n'), 0, 0);
    }
    for (LSPClient *client : clients)
        client->beginShutdown();
    const QDeadlineTimer deadline(LSPClient::kShutdownWaitMs);
    for (LSPClient *client : clients) {
        client->finishShutdown(deadline);
        client->deleteLater();
    }
    languages.removeDuplicates();
    for (const QString &lang : languages)
        emit serverStopped(lang);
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

QStringList LSPManager::projectFiles(const QString &language) const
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

// A cap past any real path depth: cdUp stops at the root first.
constexpr int kMaxRootDepth = 128;

QString LSPManager::projectRoot(const QString &filePath, const QString &language) const
{
    const QStringList markers = projectFiles(language);
    const QDir fileDir = QFileInfo(filePath).absoluteDir();
    const QString home = QDir::cleanPath(QDir::homePath());
    QDir dir = fileDir;
    for (int depth = 0; depth < kMaxRootDepth && !markers.isEmpty(); ++depth) {
        const QString path = QDir::cleanPath(dir.absolutePath());
        if (path == home || dir.isRoot())
            break;  // a stray ~/package.json does not make $HOME a project
        for (const QString &marker : markers)
            if (QFileInfo::exists(dir.filePath(marker))) return path;
        if (!dir.cdUp()) break;
    }
    return QDir::cleanPath(fileDir.absolutePath());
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
