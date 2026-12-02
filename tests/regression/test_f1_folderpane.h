// F1 folder pane, shared helpers (spec 2026-12-02-folder-pane.md, §3.1, §3.2).
// test_f1_folderpane.cpp holds T1 and T2; test_f1_folderpane_ui.cpp holds the
// dock, the actions and the FileExplorer fixes of §3.1 and §3.6.
#pragma once

#include "support.h"

#include "core/documentmanager.h"
#include "ui/editor.h"
#include "ui/fileexplorer.h"
#include "ui/mainwindow.h"
#include "ui/tabwidget.h"

#include <QAction>
#include <QApplication>
#include <QDialog>
#include <QDir>
#include <QDockWidget>
#include <QFileDialog>
#include <QFileSystemModel>
#include <QLabel>
#include <QMimeData>
#include <QTimer>
#include <QToolButton>
#include <QTreeView>
#include <QUrl>

namespace f1 {

// Rejects every modal that appears and records its class: no folder route may
// raise one (spec §3.2, "no modal dialog"). Without it a stray message box
// would block the suite until ctest's timeout.
class ModalGuard
{
public:
    ModalGuard()
    {
        QObject::connect(&m_timer, &QTimer::timeout, [this]() {
            QWidget *modal = QApplication::activeModalWidget();
            if (!modal) return;
            seen << QString::fromLatin1(modal->metaObject()->className());
            if (auto *dialog = qobject_cast<QDialog *>(modal)) dialog->reject();
            else modal->close();
        });
        m_timer.start(20);
    }
    QStringList seen;

private:
    QTimer m_timer;
};

// Answers the next QFileDialog: picks `dir`, or cancels when it is empty.
// `shown` records that a dialog appeared at all.
class FolderDialogAnswer
{
public:
    explicit FolderDialogAnswer(const QString &dir) : m_dir(dir)
    {
        QObject::connect(&m_timer, &QTimer::timeout, [this]() {
            auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
            if (!dialog) return;
            shown = true;
            if (m_dir.isEmpty()) {
                dialog->reject();
                return;
            }
            dialog->setDirectory(m_dir);  // a directory dialog returns the one it shows
            static_cast<QDialog *>(dialog)->accept();  // public in QDialog
        });
        m_timer.start(20);
    }
    bool shown = false;

private:
    QString m_dir;
    QTimer m_timer;
};

inline QDockWidget *folderDock(MainWindow &mw)
{
    return mw.findChild<QDockWidget *>(QStringLiteral("folderPaneDock"));
}

inline FileExplorer *explorerOf(MainWindow &mw)
{
    QDockWidget *dock = folderDock(mw);
    return dock ? qobject_cast<FileExplorer *>(dock->widget()) : nullptr;
}

inline QAction *actionNamed(MainWindow &mw, const char *name)
{
    return mw.findChild<QAction *>(QString::fromLatin1(name));
}

// The file paths of every tab in pane 1 (an untitled tab gives "").
inline QStringList tabPaths(MainWindow &mw)
{
    QStringList paths;
    for (int i = 0; i < mw.tabWidget()->count(); ++i) {
        auto *editor = qobject_cast<Editor *>(mw.tabWidget()->widget(i));
        paths << (editor && editor->document() ? editor->document()->filePath() : QString());
    }
    return paths;
}

inline QMimeData *urlMime(const QStringList &paths)
{
    auto *mime = new QMimeData;
    QList<QUrl> urls;
    for (const QString &path : paths) urls << QUrl::fromLocalFile(path);
    mime->setUrls(urls);
    return mime;
}

// A drag entering and dropping on `target` at its centre.
inline void dropOn(QWidget *target, QMimeData *mime)
{
    const QPoint at = target->rect().center();
    QDragEnterEvent enter(at, Qt::CopyAction, mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(target, &enter);
    QDropEvent drop(at, Qt::CopyAction, mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(target, &drop);
}

// What a real double-click delivers: press, release, double-click, release.
// QTest::mouseDClick on a widget sends the double-click event alone, which an
// item view takes as a press on a new item.
inline void doubleClick(QWidget *target, const QPoint &at)
{
    QTest::mouseClick(target, Qt::LeftButton, {}, at);
    QTest::mouseDClick(target, Qt::LeftButton, {}, at);
    QTest::mouseRelease(target, Qt::LeftButton, {}, at);
}

inline bool makeFile(const QString &path, const QByteArray &bytes = QByteArray("text\n"))
{
    return regression::writeBytes(path, bytes);
}

inline bool showActive(QWidget &w)
{
    w.show();
    w.activateWindow();
    return QTest::qWaitForWindowActive(&w);
}

} // namespace f1

// The F1 objects the cases use: a missing one fails the case, not the suite.
#define F1_REQUIRE_PANE(mw)                                       \
    do {                                                          \
        QVERIFY(f1::explorerOf(mw));                              \
        QVERIFY(f1::actionNamed(mw, "folderPaneAction"));         \
        QVERIFY(f1::actionNamed(mw, "openFolderAction"));         \
        QVERIFY(f1::actionNamed(mw, "closeFolderAction"));        \
    } while (0)

class TestF1FolderPane : public QObject
{
    Q_OBJECT

private slots:
    void cleanup();
    // T1 (test_f1_folderpane.cpp)
    void openFileQuietlyRefusesAFolder();
    void folderDroppedOnTheEditorBecomesTheRoot();
    void folderDroppedOnTheWindowBecomesTheRoot();
    // T2 (test_f1_folderpane.cpp)
    void launchTakesTheLastFolderAndOpensTheFiles();
    void trailingSlashIsCleaned();
    void forwardedLaunchSplitsTheSameWay();
    // §3.1, §3.5 missing folder, §3.6 styling (test_f1_folderpane_ui.cpp)
    void dockIsCreatedHiddenOnTheLeft();
    void setFolderRootShowsAndCloseFolderClears();
    void checkingWithNoRootAsksAndCancelUnchecks();
    void dockCloseButtonUnchecks();
    void stacksWithTheOutlineDock();
    void missingFolderIsKeptAndShownAsNotFound();
    void explorerHasNoRootAndIconButtons();
    void explorerOpenFolderButtonUsesTheWindowDialog();
    void clickingAFolderTogglesItAndAFileOpensIt();
    void explorerFollowsTheTheme();
    // Umar's output gate on PR #64: M1, m2, m3
    void popupMenuHasNoFolderDockToggle();
    void checkedButHiddenPaneShowsOnTheFirstClick();
    void refreshFindsAFolderMountedLater();
};
