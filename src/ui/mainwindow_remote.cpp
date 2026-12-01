// MainWindow: remote file editing (open over ssh, upload on save).
#include "mainwindow.h"
#include "editor.h"
#include "notificationbar.h"
#include "remoteconnectiondialog.h"
#include "core/document.h"
#include "core/remotefilestore.h"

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

// Uploads run after the local save. The document is never reported as
// uploaded before the host confirms it: a failure marks it modified again and
// keeps an error with Retry open until the user answers it.
void MainWindow::uploadRemoteFile(const QString &localPath)
{
    auto it = m_remoteFiles.find(localPath);
    if (it == m_remoteFiles.end())
        return;
    const int generation = ++it->uploadGeneration;
    it->uploadPending = true;
    if (it->uploadErrorBox)
        it->uploadErrorBox->close();
    const RemoteConnection::ConnectionInfo info = it->connInfo;
    const QString remotePath = it->remotePath;

    auto *conn = new RemoteConnection(this);
    conn->setConnectionInfo(info);
    connect(conn, &RemoteConnection::fileUploaded,
            this, [this, conn, localPath, generation](const QString &) {
        onRemoteUploadFinished(localPath, generation, QString());
        conn->deleteLater();
    });
    connect(conn, &RemoteConnection::connectionError,
            this, [this, conn, localPath, generation](const QString &err) {
        onRemoteUploadFinished(localPath, generation, err);
        conn->deleteLater();
    });
    if (m_notificationBar)
        m_notificationBar->showMessage(tr("Uploading to %1...").arg(remotePath));
    conn->uploadFile(localPath, remotePath);
}

void MainWindow::onRemoteUploadFinished(const QString &localPath, int generation,
                                        const QString &error)
{
    auto it = m_remoteFiles.find(localPath);
    if (it == m_remoteFiles.end() || it->uploadGeneration != generation)
        return;  // a newer upload of this file decides its state
    it->uploadPending = false;
    it->uploadFailed = !error.isEmpty();
    if (it->uploadFailed) {
        markRemoteDocumentUnsaved(localPath);
        showRemoteUploadError(localPath, error);
        return;
    }
    if (m_notificationBar)
        m_notificationBar->showMessage(tr("Uploaded to %1").arg(it->remotePath));
    if (it->tabClosed)
        releaseRemoteFile(localPath);
}

// Sticky until the next successful save: undoing back to the save point does
// not clear it, since the host still has the old content.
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
