// MainWindow: remote file editing (open over ssh, upload on save).
#include "mainwindow.h"
#include "editor.h"
#include "notificationbar.h"
#include "remoteconnectiondialog.h"
#include "core/document.h"
#include "core/remotefilestore.h"
#include "core/textbuffer.h"

#include <QFileInfo>
#include <QMessageBox>
#include <QPushButton>

// ── Remote file editing ─────────────────────────────────────────────

void MainWindow::openRemoteFile()
{
    auto *dlg = new RemoteConnectionDialog(this);

    connect(dlg, &RemoteConnectionDialog::fileSelected,
            this, &MainWindow::onRemoteFileSelected);

    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->exec();
}

void MainWindow::onRemoteFileSelected(
    const RemoteConnection::ConnectionInfo &info,
    const QString &remotePath)
{
    // A fresh path in the private per-session directory: never a predictable
    // name in the shared temp directory, never another tab's copy.
    if (!m_remoteStore)
        m_remoteStore = std::make_unique<RemoteFileStore>();
    const QString localPath = m_remoteStore->newLocalPath(remotePath);
    if (localPath.isEmpty()) {
        QMessageBox::warning(this, tr("Remote Error"),
                             tr("Could not create a private temporary directory for %1.")
                                 .arg(remotePath));
        return;
    }

    // Track this as a remote file before download completes
    RemoteFileEntry entry;
    entry.connInfo   = info;
    entry.remotePath = remotePath;
    m_remoteFiles[localPath] = entry;

    // Download via scp then open
    auto *conn = new RemoteConnection(this);
    conn->setConnectionInfo(info);

    connect(conn, &RemoteConnection::fileDownloaded,
            this, [this, conn](const QString &local, const QString &) {
        openFile(local);
        if (m_notificationBar) {
            m_notificationBar->showMessage(
                tr("Opened remote file (auto-uploads on save)"));
        }
        conn->deleteLater();
    });

    connect(conn, &RemoteConnection::connectionError,
            this, [this, conn, localPath](const QString &err) {
        m_remoteFiles.remove(localPath);
        m_remoteStore->removeLocalCopy(localPath);
        QMessageBox::warning(this, tr("Remote Error"), err);
        conn->deleteLater();
    });

    conn->downloadFile(remotePath, localPath);
}

// Uploads run after the local save, one at a time per file: a save while an
// upload runs is queued and uploaded when that one ends, so an older, slower
// `cat >` can never finish last. Until the last upload has succeeded the
// document reads modified; a failure keeps it so and opens an error with Retry.
void MainWindow::uploadRemoteFile(const QString &localPath)
{
    auto it = m_remoteFiles.find(localPath);
    if (it == m_remoteFiles.end())
        return;
    if (it->uploadErrorBox)
        it->uploadErrorBox->close();
    markRemoteDocumentUnsaved(localPath);
    if (it->uploadPending) {
        it->reuploadAfter = true;
        return;
    }
    startRemoteUpload(localPath);
}

void MainWindow::startRemoteUpload(const QString &localPath)
{
    RemoteFileEntry &entry = m_remoteFiles[localPath];
    entry.uploadPending = true;
    const QString remotePath = entry.remotePath;

    auto *conn = new RemoteConnection(this);
    conn->setConnectionInfo(entry.connInfo);
    connect(conn, &RemoteConnection::fileUploaded, this, [this, conn, localPath](const QString &) {
        onRemoteUploadFinished(localPath, QString());
        conn->deleteLater();
    });
    connect(conn, &RemoteConnection::connectionError,
            this, [this, conn, localPath](const QString &err) {
        onRemoteUploadFinished(localPath, err);
        conn->deleteLater();
    });
    if (m_notificationBar)
        m_notificationBar->showMessage(tr("Uploading to %1...").arg(remotePath));
    conn->uploadFile(localPath, remotePath);
}

void MainWindow::onRemoteUploadFinished(const QString &localPath, const QString &error)
{
    auto it = m_remoteFiles.find(localPath);
    if (it == m_remoteFiles.end())
        return;
    it->uploadPending = false;
    if (it->reuploadAfter) {  // a newer save is waiting: it decides the state
        it->reuploadAfter = false;
        startRemoteUpload(localPath);
        return;
    }
    it->uploadFailed = !error.isEmpty();
    if (it->uploadFailed) {
        showRemoteUploadError(localPath, error);
        return;
    }
    markRemoteDocumentUploaded(localPath);
    if (m_notificationBar)
        m_notificationBar->showMessage(tr("Uploaded to %1").arg(it->remotePath));
    if (it->tabClosed)
        releaseRemoteFile(localPath);
}

// Clean again only when the text is still what was saved and uploaded; edits
// made since keep it modified.
void MainWindow::markRemoteDocumentUploaded(const QString &localPath)
{
    for (Editor *editor : allEditors()) {
        Document *doc = editor->document();
        if (doc && doc->filePath() == localPath) {
            if (doc->buffer()->isSavePoint())
                doc->setModified(false);
            updateTabTextForDocument(doc);
            break;
        }
    }
    updateWindowTitle();
}

// Sticky until an upload succeeds: undoing back to the save point does not
// clear it, since the host does not have that text yet.
void MainWindow::markRemoteDocumentUnsaved(const QString &localPath)
{
    for (Editor *editor : allEditors()) {
        Document *doc = editor->document();
        if (doc && doc->filePath() == localPath) {
            doc->setModified(true);
            updateTabTextForDocument(doc);
            break;
        }
    }
    updateWindowTitle();
}

void MainWindow::showRemoteUploadError(const QString &localPath, const QString &error)
{
    RemoteFileEntry &entry = m_remoteFiles[localPath];
    if (entry.uploadErrorBox)
        entry.uploadErrorBox->close();
    const RemoteConnection::ConnectionInfo &ci = entry.connInfo;
    auto *box = new QMessageBox(
        QMessageBox::Critical, tr("Upload Failed"),
        tr("'%1' was saved locally but NOT uploaded to %2@%3:%4.\n\n%5\n\n"
           "The document stays marked as modified until an upload succeeds.")
            .arg(QFileInfo(localPath).fileName(), ci.username, ci.host, entry.remotePath, error),
        QMessageBox::Close, this);
    QPushButton *retry = box->addButton(tr("Retry Upload"), QMessageBox::AcceptRole);
    box->setDefaultButton(retry);
    box->setAttribute(Qt::WA_DeleteOnClose);
    connect(retry, &QPushButton::clicked, this, [this, localPath]() {
        retryRemoteUpload(localPath);
    });
    entry.uploadErrorBox = box;
    box->open();  // window-modal, and it does not block the caller
}

// With the tab open, Retry is a save (it also writes edits made since); with
// the tab closed, it uploads the kept local copy.
void MainWindow::retryRemoteUpload(const QString &localPath)
{
    for (Editor *editor : allEditors()) {
        if (editor->document() && editor->document()->filePath() == localPath) {
            saveEditor(editor);
            return;
        }
    }
    uploadRemoteFile(localPath);
}

void MainWindow::releaseRemoteFile(const QString &localPath)
{
    auto it = m_remoteFiles.find(localPath);
    if (it == m_remoteFiles.end())
        return;
    if (it->uploadPending || it->uploadFailed) {
        it->tabClosed = true;  // the upload or its Retry still reads the copy
        return;
    }
    m_remoteFiles.erase(it);
    if (m_remoteStore)
        m_remoteStore->removeLocalCopy(localPath);
}
