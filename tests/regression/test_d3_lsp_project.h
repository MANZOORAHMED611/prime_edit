#pragma once

// D3 suite: the MainWindow fixture shared by test_d3_lsp_remote.cpp and
// test_d3_lsp_apply.cpp. Each language's fake server logs to
// <dir>/<language>.log.

#include "support.h"
#include "test_d3_lsp_remote.h"

#include "core/document.h"
#include "core/lspclient.h"
#include "core/lspmanager.h"
#include "ui/editor.h"
#include "ui/mainwindow.h"
#include "ui/notificationbar.h"

#include <QAbstractButton>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QMessageBox>
#include <QSettings>
#include <QTimer>
#include <QUrl>

#include <memory>

namespace d3 {

// The QSettings key the bridge remembers trusted project roots in.
inline const char *trustKey() { return "lsp/trustedProjectRoots"; }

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

// Answers every QMessageBox that becomes visible while it is alive (modal
// ones too, from inside their exec loop): clicks the first button whose text
// holds one of labels, in order of preference. Records each box's text.
class BoxAnswerer
{
public:
    explicit BoxAnswerer(const QStringList &labels) : m_labels(labels)
    {
        QObject::connect(&m_timer, &QTimer::timeout, [this]() { answer(); });
        m_timer.start(20);
    }
    QStringList texts() const { return m_texts; }

private:
    void answer()
    {
        for (QWidget *w : QApplication::topLevelWidgets()) {
            auto *box = qobject_cast<QMessageBox *>(w);
            if (!box || !box->isVisible() || box->property("answered").toBool())
                continue;
            for (const QString &label : m_labels) {
                for (QAbstractButton *b : box->buttons()) {
                    if (b->text().remove(QLatin1Char('&')).contains(label, Qt::CaseInsensitive)) {
                        box->setProperty("answered", true);
                        m_texts << box->text();
                        b->click();
                        return;
                    }
                }
            }
        }
    }
    QTimer m_timer;
    QStringList m_labels;
    QStringList m_texts;
};

// A project directory, its servers' logs and a window.
struct Project {
    regression::TempDir dir;
    QString root = dir.filePath(QStringLiteral("proj"));
    std::unique_ptr<MainWindow> window = std::make_unique<MainWindow>();

    Project() { QDir().mkpath(root); }
    QString log(const QString &language) const { return dir.filePath(language + QStringLiteral(".log")); }
    QString write(const QString &name, const QByteArray &bytes) const
    {
        const QString path = root + QLatin1Char('/') + name;
        QDir().mkpath(QFileInfo(path).absolutePath());
        return regression::writeBytes(path, bytes) ? path : QString();
    }
    int count(const QString &language, const QString &method, const QString &path) const
    {
        int n = 0;
        for (const QJsonObject &m : logged(log(language), method))
            n += m["params"]["textDocument"]["uri"].toString() == uriOf(path);
        return n;
    }
    LSPClient *client(const QString &language) { return LSPManager::instance().clientForLanguage(language); }
    Editor *editorFor(const QString &path) const
    {
        for (Editor *e : window->allEditors())
            if (e->document() && e->document()->filePath() == path)
                return e;
        return nullptr;
    }
    QString notification() const
    {
        const NotificationBar *bar = window->findChild<NotificationBar *>();
        const QLabel *label = bar ? bar->findChild<QLabel *>() : nullptr;
        return bar && bar->isVisible() && label ? label->text() : QString();
    }
};

}  // namespace d3
