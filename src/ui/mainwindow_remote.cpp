// MainWindow: remote file editing (open over ssh, upload on save).
#include "mainwindow.h"
#include "ui/untrustedtext.h"
#include "editor.h"
#include "notificationbar.h"
#include "remoteconnectiondialog.h"
#include "core/document.h"
#include "core/remotefilestore.h"
#include "core/session.h"
#include "core/textbuffer.h"
#include "utils/settings.h"

#include <QElapsedTimer>
#include <QEventLoop>
#include <QFileInfo>
#include <QTimer>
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
                             UntrustedText::richText(
                                 tr("Could not create a private temporary directory for %1.")
                                     .arg(remotePath)));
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
        QMessageBox::warning(this, tr("Remote Error"), UntrustedText::richText(err));
        conn->deleteLater();
    });

    conn->downloadFile(remotePath, localPath);
}

// Uploads run after the local save, one at a time per file: a save while an
// upload runs is queued and uploaded when that one ends, so an older, slower
// upload can never finish last. Until the last upload has succeeded the
// document reads modified; a failure keeps it so and opens an error with Retry.
void MainWindow::uploadRemoteFile(const QString &localPath)
{
    auto it = m_remoteFiles.find(localPath);
    if (it == m_remoteFiles.end())
        return;
    if (it->uploadErrorBox)
        it->uploadErrorBox->close();
    markRemoteDocumentUnsaved(localPath);
    if (m_remoteStore)
        m_remoteStore->setUnsynced(localPath, remoteTarget(*it));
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
    if (m_remoteStore)
        m_remoteStore->setSynced(localPath);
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
    box->setTextFormat(Qt::PlainText);  // remote name and ssh stderr (ui/untrustedtext.h)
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

QString MainWindow::remoteTarget(const RemoteFileEntry &entry) const
{
    const RemoteConnection::ConnectionInfo &ci = entry.connInfo;
    return QStringLiteral("%1@%2 port %3: %4").arg(ci.username, ci.host).arg(ci.port)
        .arg(entry.remotePath);
}

// Quit never drops an edit the host lacks. Running uploads get time to
// finish; whatever is still not uploaded is retried, kept, or the quit is
// cancelled. There is no "discard": a kept copy costs a file, a lost one an edit.
bool MainWindow::settleRemoteFilesBeforeQuit()
{
    constexpr int kUploadWaitMs = 15000;
    for (;;) {
        waitForRemoteUploads(kUploadWaitMs);
        const QStringList unsynced = unsyncedRemoteFiles();
        if (unsynced.isEmpty())
            return true;
        switch (askAboutUnsyncedRemoteFiles(unsynced)) {
        case RemoteQuitChoice::Cancel:
            return false;
        case RemoteQuitChoice::Keep:
            keepUnsyncedRemoteCopies();
            return true;
        case RemoteQuitChoice::Retry:
            for (const QString &localPath : unsynced)
                retryRemoteUpload(localPath);
            break;
        }
    }
}

void MainWindow::waitForRemoteUploads(int timeoutMs)
{
    auto pending = [this]() {
        for (const RemoteFileEntry &entry : qAsConst(m_remoteFiles)) {
            if (entry.uploadPending)
                return true;
        }
        return false;
    };
    if (pending() && m_notificationBar)
        m_notificationBar->showMessage(tr("Waiting for remote uploads to finish..."));
    QElapsedTimer timer;
    timer.start();
    while (pending() && timer.elapsed() < timeoutMs) {
        QEventLoop loop;
        QTimer::singleShot(50, &loop, &QEventLoop::quit);
        loop.exec();
    }
}

QStringList MainWindow::unsyncedRemoteFiles() const
{
    QStringList paths;
    for (auto it = m_remoteFiles.cbegin(); it != m_remoteFiles.cend(); ++it) {
        if (it->uploadPending || it->uploadFailed)
            paths << it.key();
    }
    return paths;
}

MainWindow::RemoteQuitChoice MainWindow::askAboutUnsyncedRemoteFiles(const QStringList &localPaths)
{
    QStringList targets;
    for (const QString &localPath : localPaths) {
        RemoteFileEntry &entry = m_remoteFiles[localPath];
        if (entry.uploadErrorBox)
            entry.uploadErrorBox->close();  // this question replaces it
        targets << remoteTarget(entry) + (entry.uploadPending ? tr(" (upload still running)") : QString());
    }
    QMessageBox box(QMessageBox::Warning, tr("Remote Files Not Uploaded"),
                    tr("These remote files have changes the host does not have:\n\n%1\n\n"
                       "Retry the upload, or quit and keep the local copies in %2.")
                        .arg(targets.join(QLatin1Char('\n')), RemoteFileStore::keptRoot()),
                    QMessageBox::Cancel, this);
    box.setTextFormat(Qt::PlainText);  // remote names (ui/untrustedtext.h)
    QPushButton *retry = box.addButton(tr("Retry Upload"), QMessageBox::AcceptRole);
    QPushButton *keep = box.addButton(tr("Keep Local Copies and Quit"), QMessageBox::DestructiveRole);
    box.setDefaultButton(retry);
    box.setEscapeButton(QMessageBox::Cancel);
    box.exec();
    if (box.clickedButton() == retry)
        return RemoteQuitChoice::Retry;
    return box.clickedButton() == keep ? RemoteQuitChoice::Keep : RemoteQuitChoice::Cancel;
}

// One message for everything that was not uploaded: where each copy now is,
// whether it was moved to the kept directory or could not be.
static QString keptCopiesReport(const RemoteFileStore::KeepResult &result)
{
    QString text;
    if (!result.kept.isEmpty())
        text += MainWindow::tr("Their local copies were kept:\n\n%1\n\n"
                               "Next to each, a .remote-target.txt file names the host and "
                               "path it belongs to.").arg(result.kept.join(QLatin1Char('\n')));
    if (!result.notMoved.isEmpty())
        text += MainWindow::tr("%1These copies could not be moved and are still here; save them "
                               "elsewhere before the temporary directory is cleared:\n\n%2")
                    .arg(text.isEmpty() ? QString() : QStringLiteral("\n\n"),
                         result.notMoved.join(QLatin1Char('\n')));
    return text;
}

void MainWindow::keepUnsyncedRemoteCopies()
{
    const RemoteFileStore::KeepResult result =
        m_remoteStore ? m_remoteStore->preserveUnsynced() : RemoteFileStore::KeepResult();
    if (result.kept.isEmpty() && result.notMoved.isEmpty())
        return;
    QMessageBox::information(this, tr("Local Copies Kept"),
                             UntrustedText::richText(
                                 tr("These files were not uploaded. %1").arg(keptCopiesReport(result))));
}

// The window's own store does not exist yet (it is created on the first remote
// open), and a live session's store holds its .owner lock, so the sweep only
// ever touches a crashed session's directory (C1).
RemoteFileStore::KeepResult MainWindow::restoreStartupState()
{
    const RemoteFileStore::KeepResult leftovers = RemoteFileStore::recoverLeftovers();
    Session::instance().restoreDrafts(this);
    if (Settings::instance().restoreSession())
        Session::instance().restoreFiles(this);
    return leftovers;
}

void MainWindow::reportRemoteLeftovers(const RemoteFileStore::KeepResult &result)
{
    if (result.kept.isEmpty() && result.notMoved.isEmpty())
        return;
    showNotification(tr("A previous session ended before some remote files were uploaded. %1")
                         .arg(keptCopiesReport(result)));
}

void MainWindow::recoverRemoteLeftovers()
{
    reportRemoteLeftovers(RemoteFileStore::recoverLeftovers());
}
