#include "pluginmanager.h"
#include <QDir>
#include <QDebug>
#include <QSettings>
#include <QStandardPaths>
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QJsonObject>

#include <grp.h>
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>

#include "utils/fileutils.h"

namespace {
// Additive QSettings key: the runtime name() a plugin without a metadata
// "name" last loaded with, keyed by its file-derived id.
const QString kRuntimeNamePrefix = QStringLiteral("Plugins/RuntimeName/");

// The user's own primary group when it is a user private group: named after
// the user, with no other listed member. Ubuntu gives every user one and a
// umask of 0002, so a plugin directory the user makes is 0775 yet writable by
// the user alone.
bool isUserPrivateGroup(gid_t gid)
{
    if (gid != ::getgid())
        return false;
    const struct passwd *pw = ::getpwuid(::getuid());
    const struct group *gr = ::getgrgid(gid);
    if (!pw || !gr || qstrcmp(pw->pw_name, gr->gr_name) != 0)
        return false;
    for (char **member = gr->gr_mem; *member; ++member)
        if (qstrcmp(*member, pw->pw_name) != 0)
            return false;
    return true;
}

// Owned by this user or root, and writable by no one else: not by others,
// and by the group only when the group is this user's private group.
bool onlyOwnerCanWrite(const struct stat &st)
{
    if (st.st_uid != ::getuid() && st.st_uid != 0)
        return false;
    if ((st.st_mode & S_IWOTH) != 0)
        return false;
    return (st.st_mode & S_IWGRP) == 0 || isUserPrivateGroup(st.st_gid);
}
} // namespace

PluginManager::PluginManager()
{
    // Default plugin directories (most-specific first)
    QString appDir = QCoreApplication::applicationDirPath();
    m_pluginDirs.append(appDir + "/plugins");

    QString configDir = QStandardPaths::writableLocation(
        QStandardPaths::AppConfigLocation);
    m_pluginDirs.append(configDir + "/plugins");

    QString dataDir = QStandardPaths::writableLocation(
        QStandardPaths::AppDataLocation);
    m_pluginDirs.append(dataDir + "/plugins");

    // System-wide locations
    m_pluginDirs.append("/usr/lib/prime-edit/plugins");
    m_pluginDirs.append("/usr/share/prime-edit/plugins");
    m_pluginDirs.append("/usr/local/share/prime-edit/plugins");
}

PluginManager::~PluginManager()
{
    unloadAllPlugins();
}

PluginManager &PluginManager::instance()
{
    static PluginManager inst;
    return inst;
}

void PluginManager::setEditorAPI(EditorAPI *api)
{
    m_editorAPI = api;
}

// ----------------------------------------------------------------
// Loading / unloading
// ----------------------------------------------------------------

void PluginManager::loadPlugins()
{
#ifdef Q_OS_WIN
    const QStringList filters{QStringLiteral("*.dll")};
#elif defined(Q_OS_MAC)
    const QStringList filters{QStringLiteral("*.dylib")};
#else
    const QStringList filters{QStringLiteral("*.so")};
#endif
    for (const QString &dir : m_pluginDirs) {
        QDir pluginDir(dir);
        if (!pluginDir.exists() || !isSafePluginDirectory(dir)) {
            continue;
        }
        const QStringList files = pluginDir.entryList(filters, QDir::Files);
        for (const QString &file : files) {
            // Called once from MainWindow; a repeated pass loads nothing twice.
            const QString path = pluginDir.absoluteFilePath(file);
            if (!isKnownPluginFile(path) && isSafePluginFile(path, dir)) {
                loadPlugin(path);
            }
        }
    }
}

// The enabled state is checked from the plugin's metadata, which QPluginLoader
// reads from the file without loading it: a disabled plugin's code never runs
// (C4). Only an enabled plugin is loaded, constructed and initialised.
void PluginManager::loadPlugin(const QString &filePath)
{
    auto *loader = new QPluginLoader(filePath);
    const QJsonObject meta = loader->metaData();
    if (meta.value(QStringLiteral("IID")).toString() != QLatin1String(PluginInterface_iid)) {
        emit pluginError(filePath, meta.isEmpty() ? loader->errorString()
                                                  : QStringLiteral("Not a valid PrimeEdit plugin"));
        delete loader;
        return;
    }
    PluginEntry described = describePlugin(meta, filePath);
    // Listed under the runtime name it last loaded with, so the Plugins
    // dialog shows one name whether or not the plugin is enabled.
    described.name = QSettings().value(kRuntimeNamePrefix + described.id, described.id).toString();
    if (!isPluginEnabled(described.id)) {
        delete loader;
        if (!m_plugins.contains(described.name)) {
            m_plugins[described.name] = described;
        }
        return;
    }
    PluginInterface *iface = instantiatePlugin(loader, filePath);
    if (!iface) {
        return;
    }
    PluginEntry entry = described;
    entry.loader = loader;
    entry.interface = iface;
    entry.name = iface->name();
    rememberRuntimeName(entry);
    if (!hasEnabledState(entry.id) && !isPluginEnabled(entry.name)) {
        // Disabled under its runtime name by an older version, which wrote no
        // id key: record the id too, so the next start runs none of its code.
        // Once an id key exists it alone decides (gate round 1, M1).
        setPluginEnabled(entry.id, false);
        dropPlugin(loader);
        entry.loader = nullptr;
        entry.interface = nullptr;
        m_plugins[entry.name] = entry;
        return;
    }
    if (!initialisePlugin(entry)) {
        return;
    }
    entry.loaded = true;
    m_plugins[entry.name] = entry;
    emit pluginLoaded(entry.name);
}

// Loads the library and builds its root object. Null, with the loader freed
// and an error emitted, if it is not a PrimeEdit plugin or already loaded.
PluginInterface *PluginManager::instantiatePlugin(QPluginLoader *loader, const QString &filePath)
{
    QObject *pluginObj = loader->instance();
    if (!pluginObj) {
        emit pluginError(filePath, loader->errorString());
        delete loader;
        return nullptr;
    }
    auto *iface = qobject_cast<PluginInterface *>(pluginObj);
    if (!iface) {
        emit pluginError(filePath, "Not a valid PrimeEdit plugin");
        dropPlugin(loader);
        return nullptr;
    }
    if (m_plugins.contains(iface->name())) {
        emit pluginError(filePath, "Plugin already loaded: " + iface->name());
        dropPlugin(loader);
        return nullptr;
    }
    return iface;
}

// Runs initialize(); on failure the plugin is unloaded and an error emitted.
bool PluginManager::initialisePlugin(const PluginEntry &entry)
{
    QString failure;
    try {
        if (!entry.interface->initialize(m_editorAPI)) {
            failure = "Plugin initialisation failed: " + entry.name;
        }
    } catch (const std::exception &e) {
        qWarning() << "Plugin" << entry.name << "crashed during initialize:" << e.what();
        failure = "Plugin crashed during initialize: " + entry.name;
    } catch (...) {
        qWarning() << "Plugin" << entry.name << "crashed during initialize with unknown exception";
        failure = "Plugin crashed during initialize: " + entry.name;
    }
    if (failure.isEmpty()) {
        return true;
    }
    emit pluginError(entry.filePath, failure);
    dropPlugin(entry.loader);
    return false;
}

void PluginManager::dropPlugin(QPluginLoader *loader)
{
    loader->unload();
    delete loader;
}

// An entry from the file's metadata alone. Its id, which keys the enabled
// state before any code runs, is the metadata "name", else the file's base
// name.
PluginManager::PluginEntry PluginManager::describePlugin(const QJsonObject &meta,
                                                         const QString &filePath)
{
    const QJsonObject data = meta.value(QStringLiteral("MetaData")).toObject();
    PluginEntry entry;
    entry.filePath = filePath;
    entry.id = data.value(QStringLiteral("name")).toString();
    if (entry.id.isEmpty()) {
        entry.id = QFileInfo(filePath).completeBaseName();
    }
    entry.name = entry.id;
    entry.version = data.value(QStringLiteral("version")).toString();
    entry.author = data.value(QStringLiteral("author")).toString();
    entry.description = data.value(QStringLiteral("description")).toString();
    return entry;
}

bool PluginManager::hasEnabledState(const QString &id)
{
    return QSettings().contains("Plugins/Enabled/" + id);
}

// Stored only when the runtime name differs from the id (no metadata name).
void PluginManager::rememberRuntimeName(const PluginEntry &entry)
{
    if (entry.name == entry.id) {
        return;
    }
    QSettings settings;
    if (settings.value(kRuntimeNamePrefix + entry.id).toString() != entry.name) {
        settings.setValue(kRuntimeNamePrefix + entry.id, entry.name);
    }
}

bool PluginManager::isKnownPluginFile(const QString &filePath) const
{
    for (const PluginEntry &e : m_plugins) {
        if (e.filePath == filePath) {
            return true;
        }
    }
    return false;
}

// Anyone who can write a plugin directory can run code in the editor, so a
// directory owned by another user (not root), or writable by anyone but its
// owner (others, or a group shared with other users), is skipped with a
// warning.
bool PluginManager::isSafePluginDirectory(const QString &dir)
{
    struct stat st;
    if (::stat(QFile::encodeName(dir).constData(), &st) != 0) {
        return false;
    }
    if (!onlyOwnerCanWrite(st)) {
        qWarning("Skipping plugin directory %s: owned by another user, or writable by "
                 "other users (group or world)", qPrintable(dir));
        return false;
    }
    return true;
}

// The same rule for each plugin file: in a safe directory, a .so that others
// can rewrite, or a symlink to a file elsewhere (whose directory nobody
// checked), would still run their code.
bool PluginManager::isSafePluginFile(const QString &path, const QString &dir)
{
    const QFileInfo info(path);
    if (info.isSymLink()) {
        const QString target = info.canonicalFilePath();
        if (target.isEmpty() || QFileInfo(target).absolutePath() != QFileInfo(dir).canonicalFilePath()) {
            qWarning("Skipping plugin %s: a symlink to a file outside its directory", qPrintable(path));
            return false;
        }
    }
    struct stat st;
    if (::stat(QFile::encodeName(path).constData(), &st) != 0 || !S_ISREG(st.st_mode)) {
        return false;
    }
    if (!onlyOwnerCanWrite(st)) {
        qWarning("Skipping plugin %s: owned by another user, or writable by other users "
                 "(group or world)", qPrintable(path));
        return false;
    }
    return true;
}

void PluginManager::unloadPlugin(const QString &pluginName)
{
    if (!m_plugins.contains(pluginName)) {
        return;
    }

    PluginEntry entry = m_plugins.take(pluginName);

    if (entry.loaded && entry.interface) {
        try {
            entry.interface->shutdown();
        } catch (...) {
            qWarning() << "Plugin" << entry.name << "threw in shutdown";
        }
    }

    if (entry.loader) {
        entry.loader->unload();
        delete entry.loader;
    }

    emit pluginUnloaded(pluginName);
}

void PluginManager::unloadAllPlugins()
{
    const QStringList names = m_plugins.keys();
    for (const QString &name : names) {
        unloadPlugin(name);
    }
}

// ----------------------------------------------------------------
// Enable / disable persistence
// ----------------------------------------------------------------

bool PluginManager::isPluginEnabled(const QString &name) const
{
    QSettings settings;
    return settings.value("Plugins/Enabled/" + name, true).toBool();
}

// The Plugins dialog passes the runtime name; the state is also stored under
// the file's id, which the next start checks before loading (C4).
void PluginManager::setPluginEnabled(const QString &name, bool enabled)
{
    QSettings settings;
    settings.setValue("Plugins/Enabled/" + name, enabled);
    const auto it = m_plugins.constFind(name);
    if (it != m_plugins.constEnd() && !it->id.isEmpty() && it->id != name) {
        settings.setValue("Plugins/Enabled/" + it->id, enabled);
    }
    settings.sync();
    FileUtils::tightenPrivateFile(settings.fileName());
}

// ----------------------------------------------------------------
// Queries
// ----------------------------------------------------------------

QVector<PluginInterface *> PluginManager::plugins() const
{
    QVector<PluginInterface *> result;
    for (const PluginEntry &e : m_plugins) {
        if (e.loaded && e.interface) {
            result.append(e.interface);
        }
    }
    return result;
}

PluginInterface *PluginManager::plugin(const QString &name) const
{
    if (m_plugins.contains(name) && m_plugins[name].loaded) {
        return m_plugins[name].interface;
    }
    return nullptr;
}

QStringList PluginManager::pluginNames() const
{
    return m_plugins.keys();
}

bool PluginManager::hasPlugin(const QString &name) const
{
    return m_plugins.contains(name);
}

QVector<PluginManager::PluginEntry> PluginManager::allEntries() const
{
    QVector<PluginEntry> result;
    result.reserve(m_plugins.size());
    for (const PluginEntry &e : m_plugins) {
        result.append(e);
    }
    return result;
}

QStringList PluginManager::pluginDirectories() const
{
    return m_pluginDirs;
}

void PluginManager::addPluginDirectory(const QString &dir)
{
    if (!m_pluginDirs.contains(dir)) {
        m_pluginDirs.append(dir);
    }
}

// ----------------------------------------------------------------
// Event broadcasting
// ----------------------------------------------------------------

void PluginManager::broadcastFileOpened(const QString &path)
{
    for (const PluginEntry &e : m_plugins) {
        if (e.loaded && e.interface) {
            try {
                e.interface->onFileOpened(path);
            } catch (...) {
                qWarning() << "Plugin" << e.name << "threw in onFileOpened";
            }
        }
    }
}

void PluginManager::broadcastFileSaved(const QString &path)
{
    for (const PluginEntry &e : m_plugins) {
        if (e.loaded && e.interface) {
            try {
                e.interface->onFileSaved(path);
            } catch (...) {
                qWarning() << "Plugin" << e.name << "threw in onFileSaved";
            }
        }
    }
}

void PluginManager::broadcastFileClosed(const QString &path)
{
    for (const PluginEntry &e : m_plugins) {
        if (e.loaded && e.interface) {
            try {
                e.interface->onFileClosed(path);
            } catch (...) {
                qWarning() << "Plugin" << e.name << "threw in onFileClosed";
            }
        }
    }
}

void PluginManager::broadcastTextChanged()
{
    for (const PluginEntry &e : m_plugins) {
        if (e.loaded && e.interface) {
            try {
                e.interface->onTextChanged();
            } catch (...) {
                qWarning() << "Plugin" << e.name << "threw in onTextChanged";
            }
        }
    }
}

void PluginManager::broadcastSelectionChanged(const QString &text)
{
    for (const PluginEntry &e : m_plugins) {
        if (e.loaded && e.interface) {
            try {
                e.interface->onSelectionChanged(text);
            } catch (...) {
                qWarning() << "Plugin" << e.name << "threw in onSelectionChanged";
            }
        }
    }
}

void PluginManager::broadcastLanguageChanged(const QString &lang)
{
    for (const PluginEntry &e : m_plugins) {
        if (e.loaded && e.interface) {
            try {
                e.interface->onLanguageChanged(lang);
            } catch (...) {
                qWarning() << "Plugin" << e.name << "threw in onLanguageChanged";
            }
        }
    }
}
