// Shared by the three parts of the D2 suite (sessions, files and git markers):
// test_d2_session_files.cpp (session and draft restore), test_d2_files_git.cpp
// (reload encoding, macro playback, Markdown preview images) and
// test_d2_git_markers.cpp (git change markers). Split to keep each file under
// 500 lines.
#pragma once

#include "support.h"

#include "core/document.h"
#include "core/session.h"
#include "editor_driver.h"
#include "ui/editor.h"
#include "ui/mainwindow.h"
#include "ui/notificationbar.h"
#include "ui/tabwidget.h"

#include <QApplication>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMessageBox>
#include <QStandardPaths>
#include <QTimer>

#include <algorithm>

namespace d2 {

inline QString dataDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
}

inline QString draftCacheDir()
{
    return dataDir() + "/sessions/unsaved";
}

inline void resetDraftCache()
{
    for (const QString &suffix : {"", ".new", ".old", "_tmp", ".corrupt"})
        QDir(draftCacheDir() + suffix).removeRecursively();
    QDir().mkpath(draftCacheDir());
}

inline bool writeJson(const QString &path, const QJsonObject &obj)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    return regression::writeBytes(path, QJsonDocument(obj).toJson());
}

inline QString notificationText(MainWindow &mw)
{
    auto *bar = mw.findChild<NotificationBar *>();
    if (!bar || !bar->isVisible()) return QString();
    QStringList parts;
    for (QLabel *label : bar->findChildren<QLabel *>()) parts << label->text();
    return parts.join(QLatin1Char(' '));
}

inline QString lines(const QSet<int> &set)
{
    QList<int> sorted = set.values();
    std::sort(sorted.begin(), sorted.end());
    QStringList parts;
    for (int line : sorted) parts << QString::number(line);
    return "{" + parts.join(',') + "}";
}

inline Editor *editorForFile(MainWindow &mw, const QString &path)
{
    for (Editor *editor : mw.allEditors()) {
        if (editor->document() && editor->document()->filePath() == path)
            return editor;
    }
    return nullptr;
}

// Closes every modal QMessageBox that opens while it is alive and counts
// them, so a test fails on a modal prompt instead of hanging on it.
class ModalCounter
{
public:
    ModalCounter()
    {
        QObject::connect(&m_timer, &QTimer::timeout, [this]() { closeModal(); });
        m_timer.start(20);
    }
    int count() const { return m_texts.size(); }
    QStringList texts() const { return m_texts; }

private:
    void closeModal()
    {
        auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        if (!box || box->property("d2Closed").toBool()) return;
        box->setProperty("d2Closed", true);
        m_texts << box->text();
        box->reject();
    }

    QTimer m_timer;
    QStringList m_texts;
};

} // namespace d2

class TestD2SessionFiles : public QObject
{
    Q_OBJECT

private slots:
    void init() { d2::resetDraftCache(); }
    void cleanupTestCase() { d2::resetDraftCache(); }
    // test_d2_session_files.cpp
    void missingSessionFileKeepsBookmarksOnTheirOwnTab();
    void missingSessionFilesReportedOnceWithoutModal();
    void draftWithoutTextOpensFileFromDiskAndKeepsEntry();
    void draftsRestoreInSavedTabOrder();
    void sessionFilesKeepTheirPlaceAmongDrafts();
    // test_d2_files_git.cpp
    void reloadKeepsReopenWithEncodingChoice();
    void reloadAfterConversionDetectsAgain();
    void macroPlaybackStopsWhenTargetIsDestroyed();
    void macroPlaybackSurvivesItsTabClosing();
    void markdownImageOnFifoDoesNotBlock();
    // test_d2_git_markers.cpp
    void gitMarkersDecodeLegacyEncodedFiles();
    void gitMarkersFollowSymlinkedFolder();
    void gitMarkersFollowSymlinkedFile();
    void gitMarkerShowsDeletionBeforeFirstLine();
};
