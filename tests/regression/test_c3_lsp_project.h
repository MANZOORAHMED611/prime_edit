#pragma once

// C3 suite: the MainWindow fixture shared by test_c3_lsp_window.cpp and
// test_c3_lsp_gate.cpp. Each test configures the fake as the C++ server and
// opens files in a C++ project (a compile_flags.txt beside them), so the
// bridge starts it.

#include "support.h"
#include "test_c3_lsp.h"

#include "core/document.h"
#include "core/lspclient.h"
#include "core/lspmanager.h"
#include "ui/editor.h"
#include "ui/mainwindow.h"
#include "ui/notificationbar.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QUrl>

namespace c3 {

inline QString uriOf(const QString &path)
{
    return QUrl::fromLocalFile(path).toString(QUrl::FullyEncoded);
}

inline QJsonObject textEdit(int line, int from, int to, const QString &text)
{
    return QJsonObject{{"range", QJsonObject{{"start", QJsonObject{{"line", line}, {"character", from}}},
                                             {"end", QJsonObject{{"line", line}, {"character", to}}}}},
                       {"newText", text}};
}

inline QJsonObject documentEdit(const QString &uri, const QJsonValue &version, const QJsonArray &edits)
{
    return QJsonObject{{"textDocument", QJsonObject{{"uri", uri}, {"version", version}}}, {"edits", edits}};
}

// A C++ project with the fake configured for it; open() waits for didOpen.
struct Project {
    regression::TempDir dir;
    QString root;
    QString log = dir.filePath(QStringLiteral("cpp.log"));
    MainWindow window;

    explicit Project(const QString &subdir = QString())
        : root(subdir.isEmpty() ? dir.path() : dir.filePath(subdir))
    {
        QDir().mkpath(root);
        regression::writeBytes(root + QStringLiteral("/compile_flags.txt"), "");
    }
    bool configure(const QString &modes) { return c3ConfigureCppServer(log, modes); }
    // The fake answers rename with this WorkspaceEdit; extraModes are appended.
    bool configureRename(const QJsonObject &workspaceEdit, const QString &extraModes = QString())
    {
        const QString file = dir.filePath(QStringLiteral("edit.json"));
        return regression::writeBytes(file, QJsonDocument(workspaceEdit).toJson())
            && configure(QStringLiteral("rename=") + file + extraModes);
    }
    QString write(const QString &name, const QByteArray &bytes)
    {
        const QString path = root + QLatin1Char('/') + name;
        return regression::writeBytes(path, bytes) ? path : QString();
    }
    int opened(const QString &path) const
    {
        int count = 0;
        for (const QJsonObject &m : c3Logged(log, QStringLiteral("textDocument/didOpen")))
            count += m["params"]["textDocument"]["uri"].toString() == uriOf(path);
        return count;
    }
    Editor *open(const QString &path)
    {
        Editor *editor = window.openFile(path);
        if (!editor || !QTest::qWaitFor([&] { return opened(path) > 0; }, 5000))
            return nullptr;
        return editor;
    }
    LSPClient *client() { return LSPManager::instance().clientForLanguage(QStringLiteral("c++")); }
    Editor *editorFor(const QString &path) const
    {
        for (Editor *e : window.allEditors())
            if (e->document() && e->document()->filePath() == path)
                return e;
        return nullptr;
    }
    QString notification() const
    {
        const NotificationBar *bar = window.findChild<NotificationBar *>();
        const QLabel *label = bar ? bar->findChild<QLabel *>() : nullptr;
        return bar && bar->isVisible() && label ? label->text() : QString();
    }
};

} // namespace c3
