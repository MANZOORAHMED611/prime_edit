#include "session.h"
#include "ui/mainwindow.h"
#include "ui/editor.h"
#include "ui/tabwidget.h"
#include "core/document.h"
#include "utils/fileutils.h"
#include <QFile>
#include <QDir>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QStandardPaths>
#include <QFileInfo>
#include <QTabBar>

Session &Session::instance()
{
    static Session instance;
    return instance;
}

Session::Session()
{
}

void Session::save(MainWindow *window)
{
    const QJsonObject json = windowToJson(window);
    // After a corrupt session.json, write only once the user state (files,
    // bookmarks, folds, active tab) differs from the held baseline.
    if (m_holdSessionWrites && holdProjection(json) == m_heldSession) {
        return;
    }
    m_holdSessionWrites = false;
    if (json == m_lastWritten) {
        return;
    }
    // Only a successful write is remembered, so a failed one is retried.
    FileUtils::ensurePrivateDir(QFileInfo(sessionFilePath()).absolutePath());
    if (FileUtils::writeFileAtomic(sessionFilePath(), QJsonDocument(json).toJson())) {
        m_lastWritten = json;
    }
}

void Session::rebaseHold(MainWindow *window)
{
    if (m_holdSessionWrites) {
        m_heldSession = holdProjection(windowToJson(window));
    }
}

// Geometry changes with window-manager placement, not user action.
QJsonObject Session::holdProjection(QJsonObject json)
{
    json.remove("geometry");
    return json;
}

// Returns the parsed object, or an empty one after copying an unparsable file
// to "<file>.corrupt-<timestamp>". The original is never modified.
QJsonObject Session::readSessionFile(const QString &path, bool *corrupt) const
{
    *corrupt = false;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return QJsonObject();
    }
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (doc.isObject()) {
        return doc.object();
    }
    FileUtils::preserveCorruptCopy(path);
    *corrupt = true;
    return QJsonObject();
}

// Drafts first, so a file reopened from the session finds its draft already
// placed; a corrupt session.json no longer stops draft restore.
void Session::restore(MainWindow *window)
{
    restoreDrafts(window);
    restoreFiles(window);
}

void Session::restoreFiles(MainWindow *window)
{
    bool corrupt = false;
    const QJsonObject json = readSessionFile(sessionFilePath(), &corrupt);
    if (corrupt) {
        m_heldSession = holdProjection(windowToJson(window));
        m_holdSessionWrites = true;
    }
    if (corrupt || !QFile::exists(sessionFilePath())) {
        return;
    }
    jsonToWindow(json, window);
}

QStringList Session::savedSessions() const
{
    QString path = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/sessions";
    QDir dir(path);
    if (!dir.exists()) {
        return QStringList();
    }

    QStringList result;
    for (const QString &file : dir.entryList(QStringList() << "*.json", QDir::Files)) {
        result.append(file.chopped(5));  // Remove .json
    }
    return result;
}

void Session::saveSession(const QString &name, MainWindow *window)
{
    // An explicit save by name is the user's change, so it always writes.
    FileUtils::writeFileAtomic(namedSessionPath(name),
                               QJsonDocument(windowToJson(window)).toJson());
}

void Session::loadSession(const QString &name, MainWindow *window)
{
    bool corrupt = false;
    const QJsonObject json = readSessionFile(namedSessionPath(name), &corrupt);
    if (corrupt || !QFile::exists(namedSessionPath(name))) {
        return;
    }
    jsonToWindow(json, window);
}

void Session::deleteSession(const QString &name)
{
    QFile::remove(namedSessionPath(name));
}

QString Session::sessionFilePath() const
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/session.json";
}

QString Session::namedSessionPath(const QString &name) const
{
    QString path = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/sessions";
    FileUtils::ensurePrivateDir(path);
    return path + "/" + name + ".json";
}

QJsonObject Session::windowToJson(MainWindow *window) const
{
    QJsonObject json;

    // Window geometry
    QJsonObject geometry;
    geometry["x"] = window->x();
    geometry["y"] = window->y();
    geometry["width"] = window->width();
    geometry["height"] = window->height();
    geometry["maximized"] = window->isMaximized();
    json["geometry"] = geometry;

    // Open files
    QJsonArray files;
    // Both panes: a file moved to the second view is still part of the session.
    for (Editor *editor : window->allEditors()) {
        if (!editor->document() || editor->document()->isUntitled()) {
            continue;
        }

        QJsonObject docObj;
        docObj["path"] = editor->document()->filePath();

        QJsonArray bookmarksArray;
        for (int bm : editor->bookmarks()) {
            bookmarksArray.append(bm);
        }
        docObj["bookmarks"] = bookmarksArray;

        QJsonArray foldsArray;
        for (int foldLine : editor->foldedRegions()) {
            foldsArray.append(foldLine);
        }
        docObj["foldedRegions"] = foldsArray;

        files.append(docObj);
    }
    json["files"] = files;

    // Active tab
    json["activeTab"] = window->currentTabIndex();
    folderPaneToJson(window, &json);

    return json;
}

void Session::jsonToWindow(const QJsonObject &json, MainWindow *window)
{
    // Restore geometry
    if (json.contains("geometry")) {
        QJsonObject geometry = json["geometry"].toObject();
        window->move(geometry["x"].toInt(), geometry["y"].toInt());
        window->resize(geometry["width"].toInt(), geometry["height"].toInt());
        if (geometry["maximized"].toBool()) {
            window->showMaximized();
        }
    }

    jsonToFolderPane(json, window);
    restoreSessionFiles(json["files"].toArray(), window);

    // Restore active tab
    if (json.contains("activeTab")) {
        window->setCurrentTabIndex(json["activeTab"].toInt());
    }
}

// State goes only to the editor openFileQuietly returned for this entry: a
// file that fails to open gets nothing, and the failures are reported once,
// without a modal box (Notepad++ skips missing session files silently).
void Session::restoreSessionFiles(const QJsonArray &files, MainWindow *window)
{
    QStringList failed;
    int insertAt = 0;
    for (const QJsonValue &value : files) {
        const QJsonObject docObj = value.toObject();
        const QString path = docObj["path"].toString();
        if (path.isEmpty()) {
            continue;
        }
        const QList<Editor *> before = window->allEditors();
        QString error;
        Editor *editor = window->openFileQuietly(path, &error, window->tabWidget());
        if (!editor) {
            failed << path;
            continue;
        }
        placeRestoredTab(window->tabWidget(), editor, !before.contains(editor), &insertAt);
        applyEditorState(editor, docObj);
    }
    if (!failed.isEmpty()) {
        window->showNotification(
            QObject::tr("%n file(s) from the session could not be reopened: %1", nullptr,
                        int(failed.size()))
                .arg(failed.join(QStringLiteral(", "))));
    }
}

// Session files follow the drafts restore already opened, which keep their
// order. A file already open (its draft was placed) marks the position; a file
// opened now goes right after the previous session file instead of to the end.
// Only the first view: restore opens everything there.
void Session::placeRestoredTab(TabWidget *tabs, Editor *editor, bool opened, int *insertAt)
{
    const int index = tabs->indexOf(editor);
    if (index < 0) {
        return;
    }
    if (!opened || index < *insertAt) {
        *insertAt = qMax(*insertAt, index + 1);
        return;
    }
    tabs->tabBar()->moveTab(index, *insertAt);
    ++*insertAt;
}

// Adds, never toggles: an editor that already holds a bookmark (the file was
// open already, or is listed twice) keeps it. foldAt is already idempotent.
void Session::applyEditorState(Editor *editor, const QJsonObject &docObj)
{
    QSet<int> bookmarks = editor->bookmarks();
    for (const QJsonValue &v : docObj["bookmarks"].toArray()) {
        bookmarks.insert(v.toInt());
    }
    editor->setBookmarks(bookmarks);
    for (const QJsonValue &v : docObj["foldedRegions"].toArray()) {
        editor->foldAt(v.toInt());
    }
}
