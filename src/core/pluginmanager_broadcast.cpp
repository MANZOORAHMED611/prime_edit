// PluginManager's event broadcasting: each editor event goes to every loaded
// plugin, and a plugin that throws is logged and skipped. Split from
// pluginmanager.cpp to keep each file under 500 lines.
#include "pluginmanager.h"
#include <QDebug>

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
