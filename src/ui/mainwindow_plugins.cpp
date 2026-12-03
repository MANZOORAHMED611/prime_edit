// The plugin system's EditorAPI (spec 3.8.7) and the Plugins dialog.
#include "mainwindow.h"
#include "editor.h"
#include "plugindialog.h"
#include "core/document.h"
#include "core/pluginmanager.h"

#include <QSettings>
#include <QStatusBar>

/**
 * Concrete EditorAPI that delegates to MainWindow's current editor.
 */
class MainWindowEditorAPI : public EditorAPI
{
public:
    explicit MainWindowEditorAPI(MainWindow *mw) : m_mw(mw) {}

    QString currentText() const override
    {
        Editor *ed = m_mw->currentEditor();
        return ed ? ed->toPlainText() : QString();
    }

    void setText(const QString &text) override
    {
        Editor *ed = m_mw->currentEditor();
        if (ed) {
            ed->selectAll();
            ed->insertText(text);
        }
    }

    void insertText(const QString &text) override
    {
        Editor *ed = m_mw->currentEditor();
        if (ed) {
            ed->insertText(text);
        }
    }

    QString selectedText() const override
    {
        Editor *ed = m_mw->currentEditor();
        return ed ? ed->selectedText() : QString();
    }

    void replaceSelection(const QString &text) override
    {
        Editor *ed = m_mw->currentEditor();
        if (ed) {
            ed->replaceSelection(text);
        }
    }

    int cursorPosition() const override
    {
        Editor *ed = m_mw->currentEditor();
        return ed ? ed->cursorPosition() : 0;
    }

    void setCursorPosition(int pos) override
    {
        Editor *ed = m_mw->currentEditor();
        if (ed) {
            ed->setCursorPosition(pos);
        }
    }

    int cursorLine() const override
    {
        Editor *ed = m_mw->currentEditor();
        return ed ? ed->currentLine() : 0;
    }

    int cursorColumn() const override
    {
        Editor *ed = m_mw->currentEditor();
        return ed ? ed->currentColumn() : 0;
    }

    QString currentFilePath() const override
    {
        Editor *ed = m_mw->currentEditor();
        if (ed && ed->document()) {
            return ed->document()->filePath();
        }
        return QString();
    }

    QString currentLanguage() const override
    {
        Editor *ed = m_mw->currentEditor();
        return ed ? ed->language() : QString();
    }

    void openFile(const QString &path) override
    {
        m_mw->openFile(path);
    }

    void saveCurrentFile() override
    {
        m_mw->saveFile();
    }

    void addMenuItem(const QString &menuPath, const QString &label,
                     std::function<void()> callback) override
    {
        Q_UNUSED(menuPath);
        Q_UNUSED(label);
        Q_UNUSED(callback);
        // TODO(PLUGIN-1): Implement dynamic menu registration
    }

    void addToolBarButton(const QString &iconPath, const QString &tooltip,
                          std::function<void()> callback) override
    {
        Q_UNUSED(iconPath);
        Q_UNUSED(tooltip);
        Q_UNUSED(callback);
        // TODO(PLUGIN-2): Implement dynamic toolbar registration
    }

    void showStatusMessage(const QString &message, int timeoutMs) override
    {
        if (m_mw->statusBar()) {
            m_mw->statusBar()->showMessage(message, timeoutMs);
        }
    }

    QVariant pluginSetting(const QString &key,
                           const QVariant &defaultValue) const override
    {
        QSettings settings;
        return settings.value("PluginSettings/" + key, defaultValue);
    }

    void setPluginSetting(const QString &key, const QVariant &value) override
    {
        QSettings settings;
        settings.setValue("PluginSettings/" + key, value);
    }

private:
    MainWindow *m_mw;
};

void MainWindow::initPluginSystem()
{
    m_editorAPI = new MainWindowEditorAPI(this);
    PluginManager::instance().setEditorAPI(m_editorAPI);
    PluginManager::instance().loadPlugins();
}

void MainWindow::showPluginDialog()
{
    if (!m_pluginDialog) {
        m_pluginDialog = new PluginDialog(this);
    }
    m_pluginDialog->exec();
}
