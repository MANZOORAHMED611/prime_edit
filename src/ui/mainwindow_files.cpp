// Opening, saving and closing files: the open path shared by every route,
// the save path (each function takes its editor, never the focused one)
// and closing tabs without freeing a Document another view still shows.
#include "mainwindow.h"
#include "ui/untrustedtext.h"
#include "tabwidget.h"
#include "editor.h"
#include "lspbridge.h"
#include "core/document.h"
#include "core/textbuffer.h"
#include "core/documentmanager.h"
#include "core/pluginmanager.h"
#include "syntax/languagemanager.h"
#include "utils/fileutils.h"

#include <QApplication>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>

// Brings an editor already showing path to the front in whichever pane holds it,
// so opening a file twice never creates a second editor for it.
Editor *MainWindow::activateOpenEditor(const QString &path)
{
    for (TabWidget *tw : {m_tabWidget, m_tabWidget2}) {
        if (!tw) continue;
        for (int i = 0; i < tw->count(); ++i) {
            Editor *ed = qobject_cast<Editor*>(tw->widget(i));
            if (ed && ed->document() && ed->document()->filePath() == path) {
                tw->setCurrentIndex(i);
                tw->currentWidget()->setFocus();
                pinPreviewTab(ed);  // any route but a folder-pane click pins (§3.3)
                return ed;
            }
        }
    }
    return nullptr;
}

// B4: file name, extension, then shebang, as Language > Auto-detect does
// (without its content guesses). Reads only the first line's bytes.
QString detectedLanguage(Document *doc, const QString &path)
{
    QString firstLine;
    if (TextBuffer *buffer = doc->buffer()) {
        const qint64 length = qMin<qint64>(buffer->length(), 256);
        firstLine = QString::fromUtf8(buffer->rangePointer(0, length), int(length)).section('\n', 0, 0);
    }
    return LanguageManager::instance().languageForFile(path, firstLine);
}

Editor *MainWindow::openFile(const QString &filePath)
{
    QString path = filePath;
    if (path.isEmpty()) {
        path = QFileDialog::getOpenFileName(this, tr("Open File"), QString(),
                                            FileUtils::combinedFilter());
    }

    if (path.isEmpty()) {
        return nullptr;
    }
    QString error;
    Editor *editor = openFileQuietly(path, &error);
    if (!editor) {
        QMessageBox::warning(this, tr("Error"), UntrustedText::richText(error));
    }
    return editor;
}

Editor *MainWindow::openFileQuietly(const QString &path, QString *error, TabWidget *pane,
                                    RecentFilesPolicy recent)
{
    // C1 (folder pane spec): a folder never reaches DocumentManager, whatever
    // the route (recent files, plugins, Go to Definition).
    if (QFileInfo(path).isDir()) {
        *error = tr("%1 is a folder").arg(path);
        return nullptr;
    }
    if (Editor *existing = activateOpenEditor(path)) {
        return existing;
    }
    TabWidget *tw = pane ? pane : activeTabWidget();

    QApplication::setOverrideCursor(Qt::WaitCursor);  // spec 3.10: a large view loads for seconds
    Document *doc = DocumentManager::instance().openDocument(path, recent);
    QApplication::restoreOverrideCursor();
    if (!doc) {
        const QString reason = DocumentManager::instance().lastOpenError();
        *error = reason.isEmpty() ? tr("Could not open file: %1").arg(path)
                                  : tr("Could not open file: %1\n%2").arg(path, reason);
        return nullptr;
    }

    doc->setLanguage(detectedLanguage(doc, path));

    // Taken before the new tab exists; closed once the file's tab is current.
    QPointer<Editor> pristine = solePristineUntitled();
    Editor *editor = createEditor(doc);
    int index = tw->addTab(editor, doc->displayName());
    tw->setTabIcon(index, TabBar::iconForFile(path));
    tw->setCurrentIndex(index);
    focusCurrentEditorIn(tw);
    if (pristine && isPristineUntitled(pristine))  // only without a second view: in pane 1
        closeTab(m_tabWidget, m_tabWidget->indexOf(pristine));
    showOpenNotices(doc);

    if (m_lspBridge) m_lspBridge->onEditorOpened(editor);

    PluginManager::instance().broadcastFileOpened(path);

    updateWindowTitle();
    return editor;
}

void MainWindow::saveFile()
{
    saveEditor(currentEditor());
}

void MainWindow::saveFileAs()
{
    saveEditorAs(currentEditor());
}

void MainWindow::saveAllFiles()
{
    // Each save names its editor, so no tab is activated or focused on the way.
    // Read-only and partial-view documents cannot be saved and are skipped.
    for (Editor *editor : allEditors()) {
        Document *doc = editor->document();
        if (doc && doc->isModified() && !doc->isReadOnly() && !doc->isPartialView()) {
            saveEditor(editor);
        }
    }
}

// Saves this editor's document, whichever pane holds it and whatever has focus.
// Returns true only when the file was written (SaveResult::Ok).
bool MainWindow::saveEditor(Editor *editor)
{
    if (!editor || !editor->document()) {
        return false;
    }
    Document *doc = editor->document();
    if (doc->isUntitled()) {
        return saveEditorAs(editor);
    }
    editor->syncToDocument();
    if (!writeDocument(editor, doc->filePath())) {
        return false;
    }
    finishEditorSave(editor);
    const QString localPath = doc->filePath();
    if (m_remoteFiles.contains(localPath)) {
        uploadRemoteFile(localPath);  // auto-upload a remote file's local copy
    }
    return true;
}

bool MainWindow::saveEditorAs(Editor *editor)
{
    if (!editor || !editor->document()) {
        return false;
    }
    Document *doc = editor->document();
    if (doc->isPartialView()) {
        reportSaveFailure(doc, SaveResult::PartialView);
        return false;
    }
    // A restored draft whose original could not be reopened keeps that path
    const QString suggested = doc->isUntitled() ? doc->property("originalFilePath").toString()
                                                : doc->filePath();
    const QString path = QFileDialog::getSaveFileName(this, tr("Save File As"), suggested,
                                                      FileUtils::combinedFilter());
    if (path.isEmpty()) {
        return false;
    }
    editor->syncToDocument();
    if (!writeDocument(editor, path)) {
        return false;
    }
    // The name may have changed, so detect the language again
    doc->setLanguage(detectedLanguage(doc, path));
    finishEditorSave(editor);
    return true;
}

// Writes doc to path and reports any failure. "Save directly" is offered only
// when the Document says a direct write is safe (the folder refused the temp
// file); after ENOSPC or another error it would truncate the original.
bool MainWindow::writeDocument(Editor *editor, const QString &path)
{
    Document *doc = editor->document();
    noteMixedLineEndings(doc);
    SaveResult result = doc->saveAs(path);
    if (result == SaveResult::IoError && doc->directWriteAvailable()) {
        if (!confirmDirectWrite(doc)) {
            return false;  // the user cancelled; the file is untouched
        }
        result = doc->saveAs(path, WriteMode::AllowDirect);
    }
    if (result == SaveResult::EncodeLossy) {
        return resolveEncodeLossy(editor, path);
    }
    if (result != SaveResult::Ok) {
        reportSaveFailure(doc, result);
        return false;
    }
    return true;
}

// Both modified flags are cleared here, and only after SaveResult::Ok.
void MainWindow::finishEditorSave(Editor *editor)
{
    Document *doc = editor->document();
    editor->runSyncedEdit(SyncTarget::Clean, {});
    pinPreviewTab(editor);  // a save leaves `modified` clean, so it pins here (§3.3)
    if (doc->lastSaveWasDirect()) {
        showNotification(tr("'%1' was written in place, not atomically, to keep its hard link, "
                            "owner, group or permissions.").arg(doc->displayName()));
    }
    PluginManager::instance().broadcastFileSaved(doc->filePath());
    if (m_lspBridge) m_lspBridge->onEditorSaved(editor);
    updateWindowTitle();
    updateTabTextForDocument(doc);
    updateMenuState();
}

bool MainWindow::confirmDirectWrite(Document *doc)
{
    QMessageBox box(QMessageBox::Warning, tr("Save Failed"),
                    tr("'%1' could not be saved safely: %2\n\n"
                       "The folder does not allow a temporary file, so the file cannot be "
                       "replaced atomically. Saving directly writes over the file in place; "
                       "if the write is interrupted, the file can be left incomplete.")
                        .arg(doc->displayName(), doc->lastError()),
                    QMessageBox::Cancel, this);
    box.setTextFormat(Qt::PlainText);  // names the file (ui/untrustedtext.h)
    QPushButton *direct = box.addButton(tr("Save Directly (Not Atomic)"), QMessageBox::AcceptRole);
    box.setDefaultButton(QMessageBox::Cancel);
    box.exec();
    return box.clickedButton() == direct;
}

// A Restored file is byte-identical to the original, so it is "unchanged" too.
// Only a Damaged file, whose restore also failed, gets a different sentence.
QString MainWindow::saveFailureMessage(const SaveFailureInfo &info)
{
    if (info.diskState != Document::DiskState::Damaged) {
        return tr("Could not save '%1': %2\nThe file on disk is unchanged.")
            .arg(info.displayName, info.error);
    }
    if (info.recoveryPath.isEmpty()) {
        return tr("Could not save '%1': %2\nThe write failed part-way and '%1' may be "
                  "incomplete.").arg(info.displayName, info.error);
    }
    return tr("Could not save '%1': %2\nThe write failed part-way and '%1' may be incomplete. "
              "Its previous contents were saved to %3.")
        .arg(info.displayName, info.error, info.recoveryPath);
}

// Tells the user why the save failed and what it left on disk. Every result
// but Ok leaves both modified flags set, so the close prompt and the cache
// still see the edits.
void MainWindow::reportSaveFailure(Document *doc, SaveResult result)
{
    const QString name = doc->displayName();
    switch (result) {
    case SaveResult::PartialView:
        showNotification(tr("%1, so it cannot be saved. The file on disk is unchanged.")
                             .arg(partialViewReason(doc)));
        break;
    case SaveResult::ReadOnly:
        showNotification(tr("'%1' is read-only, so it cannot be saved. "
                            "The file on disk is unchanged.").arg(name));
        break;
    case SaveResult::EncodeLossy:
    case SaveResult::IoError:
    case SaveResult::UnknownEncoding:
        QMessageBox::warning(this, tr("Save Failed"),
                             UntrustedText::richText(saveFailureMessage({name, doc->lastSaveDiskState(),
                                                 doc->recoveryCopyPath(), doc->lastError()})));
        break;
    case SaveResult::Ok:
        break;
    }
}

void MainWindow::reloadFromDisk()
{
    Editor *editor = currentEditor();
    if (!editor || !editor->document() || editor->document()->isUntitled()) {
        return;
    }
    if (editor->document()->isModified()
        && QMessageBox::question(this, tr("Reload"),
                                 UntrustedText::richText(
                                     tr("Reload '%1' from disk? Your unsaved changes will be lost.")
                                         .arg(editor->document()->displayName())),
                                 QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
        return;
    }
    reloadEditor(editor);
}

bool MainWindow::closeFile(int index)
{
    TabWidget *tw = activeTabWidget();
    return closeTab(tw, index < 0 ? tw->currentIndex() : index);
}

// True when an editor other than this one, in either pane, shows its Document.
bool MainWindow::isDocumentShownElsewhere(const Editor *editor) const
{
    const Document *doc = editor->document();
    if (!doc) return false;
    for (const Editor *other : allEditors()) {
        if (other != editor && other->document() == doc) return true;
    }
    return false;
}

// Asks what to do with a modified document before its last editor closes. The
// prompt keys on isModified() alone, so read-only documents are asked too.
// Returns false when the user cancels or the save does not complete.
bool MainWindow::confirmCloseEditor(Editor *editor)
{
    Document *doc = editor->document();
    if (!doc || !doc->isModified()) {
        return true;
    }
    if (doc->isReadOnly() || doc->isPartialView()) {
        // Save would be refused, so offer only Discard or Cancel.
        return QMessageBox::question(
                   this, tr("Unsaved Changes"),
                   UntrustedText::richText(
                       tr("'%1' is read-only, so its changes cannot be saved. Discard them?")
                           .arg(doc->displayName())),
                   QMessageBox::Discard | QMessageBox::Cancel) == QMessageBox::Discard;
    }
    const QMessageBox::StandardButton result = QMessageBox::question(
        this, tr("Save Changes"),
        UntrustedText::richText(tr("Do you want to save changes to '%1'?").arg(doc->displayName())),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    if (result == QMessageBox::Cancel) {
        return false;
    }
    // Save this editor, not whichever one has focus
    return result == QMessageBox::Discard || saveEditor(editor);
}

// Closes the tab at index in the given pane. The pane is passed explicitly so a
// close request acts on the tab bar that sent it, never on the focused pane.
bool MainWindow::closeTab(TabWidget *tw, int index)
{
    if (!tw || index < 0 || index >= tw->count()) {
        return false;
    }
    Editor *editor = qobject_cast<Editor*>(tw->widget(index));
    if (!editor) {
        return false;
    }

    // Lifetime guard: while another editor shows this Document it stays open,
    // so closing one view never frees a Document the other pane still uses.
    const bool shared = isDocumentShownElsewhere(editor);
    if (!shared && !confirmCloseEditor(editor)) {
        return false;
    }
    Document *doc = shared ? nullptr : editor->document();
    const QString closedPath = doc ? doc->filePath() : QString();

    if (doc && m_lspBridge) {
        m_lspBridge->onEditorClosed(editor);  // the document's last view
    }
    tw->removeTab(index);
    editor->deleteLater();
    if (doc) {
        DocumentManager::instance().closeDocument(doc, true);
    }
    if (!closedPath.isEmpty()) {
        m_pendingReloads.remove(closedPath);
        PluginManager::instance().broadcastFileClosed(closedPath);
        releaseRemoteFile(closedPath);  // a remote file's local copy
    }

    if (tw == m_tabWidget2) {
        checkUnsplitNeeded();  // auto-unsplit when pane 2 is now empty
    }
    // Keep one empty tab in pane 1, unless every tab is being closed to exit
    if (m_tabWidget->count() == 0 && !m_closingAll) {
        newUntitledFile();
    }
    updateWindowTitle();
    return true;
}

bool MainWindow::closeAllFiles()
{
    // Prevent closeTab from creating a new tab after each close; one is
    // created at the end instead.
    m_closingAll = true;

    // Close pane 2 first (it unsplits when empty), then pane 1. Each close names
    // its pane, so the result never depends on which pane has focus.
    while (m_tabWidget2 && m_tabWidget2->count() > 0) {
        if (!closeTab(m_tabWidget2, 0)) {
            m_closingAll = false;
            return false;
        }
    }

    while (m_tabWidget->count() > 0) {
        if (!closeTab(m_tabWidget, 0)) {
            m_closingAll = false;
            return false;
        }
    }
    m_closingAll = false;
    newUntitledFile();  // one empty tab, as closing the last tab leaves (B7, Notepad++)
    return true;
}

bool MainWindow::anySaveableModified() const
{
    for (const Editor *e : allEditors()) {
        const Document *doc = e->document();
        if (doc && doc->isModified() && !doc->isPartialView()) return true;
    }
    return false;
}
