// The folder pane's file operations (spec 2026-12-02-folder-pane-stage2,
// §3.3-§3.5, §3.7). The pane asks (FileExplorer::operationRequested); the
// window runs each operation in one order: check the root, collect the open
// documents under the item (DocumentManager::documentsUnder), call FileOps,
// and only on success retarget the documents or apply the trash tab rule,
// then write the session and drafts. Nothing here deletes, replaces or
// renames a file itself (C1, test_s2_no_permanent_delete): FileOps does.
#include "mainwindow.h"
#include "editor.h"
#include "fileexplorer.h"
#include "lspbridge.h"
#include "notificationbar.h"
#include "searchdialog.h"
#include "tabwidget.h"
#include "core/document.h"
#include "core/documentmanager.h"
#include "core/fileops.h"
#include "core/session.h"

#include <QDesktopServices>
#include <QFileInfo>
#include <QMessageBox>
#include <QPushButton>
#include <QStatusBar>
#include <QUrl>

#include <utility>

void MainWindow::setupFileOperations()
{
    connect(m_folderExplorer, &FileExplorer::operationRequested, this,
            [this](FileExplorer::Operation operation, const QString &path, const QString &target) {
                switch (operation) {
                case FileExplorer::Operation::NewFile: createFromFolderPane(false, target); break;
                case FileExplorer::Operation::NewFolder: createFromFolderPane(true, target); break;
                case FileExplorer::Operation::Rename: renameFromFolderPane(path, target); break;
                case FileExplorer::Operation::Trash: trashFromFolderPane(path); break;
                case FileExplorer::Operation::OpenContainingFolder: openContainingFolder(path); break;
                case FileExplorer::Operation::OpenInFileManager: openInFileManager(path); break;
                case FileExplorer::Operation::FindInFiles: findInFilesIn(path); break;
                }
            });
    setupMissingFiles();
}

// §3.3: O_EXCL / mkdir never replace an entry (C2). A new file opens pinned;
// a new folder is selected and expanded.
void MainWindow::createFromFolderPane(bool folder, const QString &path)
{
    const QString title = folder ? tr("New Folder") : tr("New File");
    if (refuseOutsideRoot(title, path)) return;
    const FileOpResult result = folder ? FileOps::createFolder(path) : FileOps::createFile(path);
    if (!result.ok) {
        showFileOpError(title, result.message);
        return;
    }
    noteChangedItem(path, folder);
    if (!folder) openPinnedFromFolderPane(path);
    m_folderExplorer->refreshGitMarkers();
}

// §3.4: collect, rename, retarget, then the UI of every view in both panes.
void MainWindow::renameFromFolderPane(const QString &from, const QString &to)
{
    if (refuseOutsideRoot(tr("Rename"), from)) return;
    DocumentManager &manager = DocumentManager::instance();
    const QList<DocumentManager::DocumentUnder> collected = manager.documentsUnder(from);
    QList<std::pair<QPointer<Document>, QString>> before;
    for (const DocumentManager::DocumentUnder &entry : collected)
        if (entry.document) before.append({entry.document, entry.document->filePath()});
    const FileOpResult result = FileOps::renameNoReplace(from, to);
    if (!result.ok) {
        showFileOpError(tr("Rename"), result.message);
        return;
    }
    manager.retargetDocuments(collected, to);
    for (const auto &[doc, oldPath] : before)
        if (doc && doc->filePath() != oldPath) followRename(doc, oldPath);
    updateWindowTitle();
    updateStatusBar();
    noteChangedItem(to, false);
    m_folderExplorer->refreshGitMarkers();
    saveSessionAndDraftsNow();
}

// The path-keyed UI state of a renamed document: its tabs in both panes,
// the owed reload bar and the one on screen, its language and its LSP
// registration. Preview state is left alone.
void MainWindow::followRename(Document *doc, const QString &oldPath)
{
    const QString newPath = doc->filePath();
    const auto owed = m_pendingReloads.constFind(oldPath);
    if (owed != m_pendingReloads.cend()) {
        m_pendingReloads.erase(owed);
        m_pendingReloads.insert(newPath);
    }
    if (m_notificationBar->property("reloadPath").toString() == oldPath)
        m_notificationBar->setProperty("reloadPath", newPath);
    updateTabTextForDocument(doc);
    for (Editor *editor : allEditors())
        if (editor->document() == doc) refreshTabOf(editor);
    reopenAfterRename(doc, oldPath);
}

// Q2: the language is detected again only when the extension changed. LSP
// hears of the new name exactly once: setLanguage's languageChanged makes the
// bridge close and reopen the document (onDocumentLanguageChanged); with the
// language unchanged, the window closes and reopens it for its first view.
void MainWindow::reopenAfterRename(Document *doc, const QString &oldPath)
{
    const QString newPath = doc->filePath();
    if (QFileInfo(oldPath).suffix() != QFileInfo(newPath).suffix()) {
        const QString language = detectedLanguage(doc, newPath);
        if (language != doc->language()) {
            doc->setLanguage(language);
            return;
        }
    }
    if (!m_lspBridge) return;
    for (Editor *editor : allEditors()) {
        if (editor->document() != doc) continue;
        m_lspBridge->onEditorClosed(editor);
        m_lspBridge->onEditorOpened(editor);
        return;
    }
}

// §3.5: confirm, collect, trash; on success only the documents whose own
// path is gone (G-1: not one reached through another hard link) follow the
// tab rule.
void MainWindow::trashFromFolderPane(const QString &path)
{
    if (refuseOutsideRoot(tr("Move to Trash"), path)) return;
    DocumentManager &manager = DocumentManager::instance();
    const QList<DocumentManager::DocumentUnder> collected = manager.documentsUnder(path);
    int unsaved = 0;
    for (const DocumentManager::DocumentUnder &entry : collected)
        unsaved += entry.document && entry.document->isModified() ? 1 : 0;
    if (!confirmTrash(path, unsaved)) return;
    const FileOpResult result = FileOps::moveToTrash(path);
    if (!result.ok) {
        showFileOpError(tr("Move to Trash"), result.message);
        return;
    }
    QList<QPointer<Document>> displaced;
    for (const DocumentManager::DocumentUnder &entry : manager.displacedDocuments(collected))
        displaced.append(entry.document);
    applyTrashTabRule(displaced);
    m_folderExplorer->refreshGitMarkers();
    saveSessionAndDraftsNow();
}

// The confirmation (§3.5): file, folder with its count, or link with no
// count; plus the unsaved-changes line. "Move to Trash" is the default (Q3).
bool MainWindow::confirmTrash(const QString &path, int unsavedCount)
{
    const QFileInfo item(path);
    QString text;
    if (item.isSymLink()) {
        text = tr("Move the link '%1' to the Trash? Its target is not touched.").arg(item.fileName());
    } else if (item.isDir()) {
        const EntryCount count = FileOps::countEntries(path);
        const QString items = count.overCap ? tr("more than 10 000") : QString::number(count.count);
        text = tr("Move the folder '%1' and the %2 items in it to the Trash?").arg(item.fileName(), items);
    } else {
        text = tr("Move '%1' to the Trash?").arg(item.fileName());
    }
    if (unsavedCount > 0)
        text += QStringLiteral("\n\n") + tr("%n open file(s) have unsaved changes. Their tabs stay open.", nullptr,
                                            unsavedCount);
    QMessageBox box(QMessageBox::Question, tr("Move to Trash"), text, QMessageBox::NoButton, this);
    box.setTextFormat(Qt::PlainText);  // C7
    QPushButton *move = box.addButton(tr("Move to Trash"), QMessageBox::AcceptRole);
    box.addButton(QMessageBox::Cancel);
    box.setDefaultButton(move);
    box.exec();
    return box.clickedButton() == move;
}

// Q1, C5: a clean document's views all close (its text is in the Trash); a
// modified one stays open, marked missing on disk, which drops its watch.
void MainWindow::applyTrashTabRule(const QList<QPointer<Document>> &displaced)
{
    for (const QPointer<Document> &doc : displaced) {
        if (!doc) continue;
        if (!doc->isModified()) {
            closeViewsOf(doc);
            continue;
        }
        doc->markMissingOnDisk();
        updateTabTextForDocument(doc);
        const QString name = doc->displayName();
        showNotification(QFileInfo(doc->filePath()).absoluteDir().exists()
                             ? tr("'%1' was moved to the Trash. Its tab stays open with your unsaved "
                                  "changes; Save writes it back.").arg(name)
                             : tr("'%1' was moved to the Trash. Its tab stays open with your unsaved "
                                  "changes; use Save As to keep them.").arg(name));
    }
    updateWindowTitle();
}

// Every view of doc, in both panes, through closeTab over a QPointer
// snapshot (R1-10): closing one view can unsplit and delete pane 2. closeTab
// asks before the last view of a modified document; false if that was refused.
bool MainWindow::closeViewsOf(Document *doc)
{
    QList<QPointer<Editor>> views;
    for (Editor *editor : allEditors())
        if (editor->document() == doc) views.append(editor);
    for (const QPointer<Editor> &view : views) {
        TabWidget *pane = view ? paneOf(view) : nullptr;
        if (pane && !closeTab(pane, pane->indexOf(view))) return false;
    }
    return true;
}

// §3.4 (R1-9): session.json and the drafts carry the change at once.
void MainWindow::saveSessionAndDraftsNow()
{
    if (sessionAutosaveActive()) {
        Session::instance().save(this);
        backupDrafts();
    }
}

// §3.2, C3: every operation acts only inside the open folder.
bool MainWindow::refuseOutsideRoot(const QString &title, const QString &path)
{
    if (FileOps::isInsideRoot(folderRoot(), path)) return false;
    showFileOpError(title, tr("'%1' is outside the open folder.").arg(QFileInfo(path).fileName()));
    return true;
}

void MainWindow::showFileOpError(const QString &title, const QString &message)
{
    QMessageBox box(QMessageBox::Warning, title, message, QMessageBox::Ok, this);
    box.setTextFormat(Qt::PlainText);  // C7: names and paths are plain text
    box.exec();
}

// The new name is selected in the tree, or a status note says the tree
// hides it (R1-13). QStatusBar draws its message as plain text.
void MainWindow::noteChangedItem(const QString &path, bool expand)
{
    if (!m_folderExplorer->showChangedItem(path, expand))
        statusBar()->showMessage(tr("'%1' was created; it is hidden by the filter or as a dot file.")
                                     .arg(QFileInfo(path).fileName()), 8000);
}

void MainWindow::openInFileManager(const QString &folder)
{
    QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(folder).absoluteFilePath()));
}

// The Find in Files tab with its folder set; the search text is kept.
void MainWindow::findInFilesIn(const QString &folder)
{
    ensureSearchDialog();
    m_searchDialog->setDirectory(folder);
    m_searchDialog->showTab(2);
    m_searchDialog->show();
    m_searchDialog->raise();
    m_searchDialog->activateWindow();
}
