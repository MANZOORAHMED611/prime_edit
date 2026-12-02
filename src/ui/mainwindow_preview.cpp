// Folder pane preview tabs and reveal (spec 2026-12-02-folder-pane.md §3.3,
// §3.4). A single click in the pane opens a preview tab that the next single
// click replaces in place; a double-click, Return, an edit, a save, a move
// between panes or any other open of the same path pins it, one way.
// Contracts: C2 (one preview per pane), C3 (a preview never holds unsaved
// work), C7 (reveal opens nothing), C8 (a click never prompts or closes a
// modified tab, and a failed open changes no tab).
#include "mainwindow.h"
#include "editor.h"
#include "fileexplorer.h"
#include "tabwidget.h"
#include "core/document.h"
#include "core/documentmanager.h"

#include <QPointer>

#include <utility>

// A click (preview) or a double-click or Return (pinned) on a file in the
// pane. A request that arrives while an open is running (an open can spin the
// event loop) only replaces the pending one: when the open returns, the most
// recent pending request runs, once.
void MainWindow::openFromFolderPane(const QString &path, bool pinned)
{
    m_pendingFolderOpen = path;
    m_pendingFolderPinned = pinned;
    if (m_folderOpenRunning) return;
    m_folderOpenRunning = true;
    while (!m_pendingFolderOpen.isEmpty()) {
        const QString next = std::exchange(m_pendingFolderOpen, QString());
        if (m_pendingFolderPinned) openPinnedFromFolderPane(next);
        else openPreviewFromFolderPane(next);
    }
    m_folderOpenRunning = false;
}

// §3.3 steps 1-5. The new file opens first, and only then replaces the old
// preview P at P's index (R1-1): P is never the pane's last tab, so closing
// it can never unsplit the view or add an Untitled tab. A failed open goes
// to the notification bar and leaves every tab as it was (C8).
void MainWindow::openPreviewFromFolderPane(const QString &path)
{
    if (Editor *open = findOpenEditor(path)) {
        paneOf(open)->setCurrentWidget(open);  // its preview state is unchanged
    } else {
        TabWidget *pane = activeTabWidget();
        QPointer<Editor> old = previewEditorIn(pane);
        QString error;
        Editor *editor = openFileQuietly(path, &error, pane, RecentFilesPolicy::DontRecord);
        if (!editor) {
            showNotification(error);
        } else {
            if (old && old != editor) replacePreview(pane, old, editor);
            markPreviewTab(editor);
        }
    }
    m_folderExplorer->focusTree();  // arrow keys keep moving through the tree
}

void MainWindow::replacePreview(TabWidget *pane, Editor *old, Editor *editor)
{
    const int oldIndex = pane->indexOf(old);
    if (oldIndex < 0 || !old->isPreviewTab()) return;  // pinned while the open ran: it stays
    pane->tabBar()->moveTab(pane->indexOf(editor), oldIndex);
    if (old->document()->isModified()) {
        pinPreviewTab(old);  // defensive: C3 pins on the first edit, so unreachable
        return;
    }
    closeTab(pane, pane->indexOf(old));
}

// Opens the file, or activates its tab, pinned; the editor takes the focus.
void MainWindow::openPinnedFromFolderPane(const QString &path)
{
    QString error;
    Editor *editor = openFileQuietly(path, &error);
    if (!editor) {
        showNotification(error);
        return;
    }
    pinPreviewTab(editor);  // idempotent: activateOpenEditor pinned an open one
    editor->setFocus();
}

// The editor showing path in either pane, without activating it.
Editor *MainWindow::findOpenEditor(const QString &path) const
{
    for (TabWidget *tw : {m_tabWidget, m_tabWidget2}) {
        for (int i = 0; tw && i < tw->count(); ++i) {
            auto *editor = qobject_cast<Editor *>(tw->widget(i));
            if (editor && editor->document() && editor->document()->filePath() == path) return editor;
        }
    }
    return nullptr;
}

TabWidget *MainWindow::paneOf(const Editor *editor) const
{
    for (TabWidget *tw : {m_tabWidget, m_tabWidget2}) {
        if (tw && tw->indexOf(const_cast<Editor *>(editor)) >= 0) return tw;
    }
    return nullptr;
}

// C2: a pane holds at most one preview tab.
Editor *MainWindow::previewEditorIn(TabWidget *pane) const
{
    for (int i = 0; pane && i < pane->count(); ++i) {
        auto *editor = qobject_cast<Editor *>(pane->widget(i));
        if (editor && editor->isPreviewTab()) return editor;
    }
    return nullptr;
}

void MainWindow::markPreviewTab(Editor *editor)
{
    editor->setPreviewTab(true);
    refreshTabOf(editor);
}

// Pinning is one-way and idempotent. The file goes into Open Recent now: a
// preview open skipped it (RecentFilesPolicy::DontRecord).
void MainWindow::pinPreviewTab(Editor *editor)
{
    if (!editor || !editor->isPreviewTab()) return;
    editor->setPreviewTab(false);
    refreshTabOf(editor);
    // Keep on a file gone from disk pins too; it is never added (Stage 2 R1-13).
    const Document *doc = editor->document();
    const QString path = doc && !doc->isMissingOnDisk() ? doc->filePath() : QString();
    if (!path.isEmpty()) DocumentManager::instance().addRecentFile(path);
}

// Outside a pane (between removeTab and addTab) the tab is laid out with the
// editor's flag when it is inserted.
void MainWindow::refreshTabOf(Editor *editor)
{
    if (TabWidget *pane = paneOf(editor))
        static_cast<TabBar *>(pane->tabBar())->refreshTab(pane->indexOf(editor));
}

// createEditor: modifiedChanged(true) is the single edit hook, so typing,
// Replace in Files on a background tab and EOL or encoding conversion all pin
// the tab before it can hold unsaved work, and no draft is ever a preview's
// (C3). A Save As to a new path reveals the file (§3.4).
void MainWindow::connectPreviewPins(Editor *editor)
{
    Document *document = editor->document();
    connect(document, &Document::modifiedChanged, editor, [this, editor](bool modified) {
        if (modified) pinPreviewTab(editor);
    });
    connect(document, &Document::filePathChanged, editor, [this, editor]() {
        if (editor == currentEditor()) revealInFolderPane();
    });
}

// connectTabWidget: a double-click on a preview's own tab pins it.
void MainWindow::connectTabPins(TabWidget *tw)
{
    connect(tw, &QTabWidget::tabBarDoubleClicked, this, [this, tw](int index) {
        pinPreviewTab(qobject_cast<Editor *>(tw->widget(index)));
    });
}

// §3.4: the current tab's file is selected in the tree; nothing opens (C7).
void MainWindow::revealInFolderPane()
{
    Editor *editor = m_folderExplorer ? currentEditor() : nullptr;
    if (editor && editor->document() && !editor->document()->isUntitled())
        m_folderExplorer->revealPath(editor->document()->filePath());
}
