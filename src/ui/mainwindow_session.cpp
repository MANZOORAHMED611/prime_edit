// The window against disk over time: session autosave, the draft backup,
// quitting, and the reload bar for files changed by another program.
#include "mainwindow.h"
#include "ui/untrustedtext.h"
#include "editor.h"
#include "notificationbar.h"
#include "core/document.h"
#include "core/documentmanager.h"
#include "core/session.h"
#include "utils/settings.h"

#include <QCloseEvent>
#include <QMessageBox>
#include <QPushButton>
#include <QTimer>

int MainWindow::s_sessionAutosaveIntervalMs = 5000;

void MainWindow::setupSessionAutosave()
{
    m_sessionAutosaveTimer = new QTimer(this);
    m_sessionAutosaveTimer->setInterval(s_sessionAutosaveIntervalMs);
    connect(m_sessionAutosaveTimer, &QTimer::timeout, this, [this]() {
        Session::instance().save(this);
    });

    // Unsaved-document backup (crash safety net): a crash loses at most 30 s
    // of typing. Not started here, so no draft write runs inside a startup
    // modal before restore has finished (spec P1.11 3.3.1).
    m_draftBackupTimer = new QTimer(this);
    m_draftBackupTimer->setObjectName(QStringLiteral("draftBackupTimer"));
    m_draftBackupTimer->setInterval(30000);
    connect(m_draftBackupTimer, &QTimer::timeout, this, &MainWindow::backupDrafts);
}

// Only the first failure after a success notifies, so a full disk does not
// re-post the same message every 30 s (spec P1.11 3.2.3).
void MainWindow::backupDrafts()
{
    const bool stored = Session::instance().saveUnsavedDocuments(this);
    if (!stored && !m_draftCacheFailing) {
        showNotification(tr("Unsaved changes could not be stored for recovery. "
                            "Free disk space or save your files."));
    }
    m_draftCacheFailing = !stored;
}

// Enabling rebases the corrupt-file hold on the window as restore left it, so
// startup itself is never read as a user change.
void MainWindow::setSessionAutosaveEnabled(bool enabled)
{
    if (!enabled) {
        m_sessionAutosaveTimer->stop();
        m_draftBackupTimer->stop();
        return;
    }
    Session::instance().rebaseHold(this);
    m_sessionAutosaveTimer->start();
    m_draftBackupTimer->start();
}

bool MainWindow::sessionAutosaveActive() const
{
    return m_sessionAutosaveTimer->isActive();
}

void MainWindow::setSessionAutosaveIntervalForTest(int ms)
{
    s_sessionAutosaveIntervalMs = ms;
}

// Asked only when unsaved changes could not be stored at quit. Cancel is the
// default and the Escape answer, so an accidental key press keeps the window.
bool MainWindow::confirmQuitWithoutDrafts()
{
    QMessageBox box(QMessageBox::Warning, tr("Unsaved changes could not be kept"),
                    tr("Unsaved changes could not be kept"), QMessageBox::Cancel, this);
    box.setInformativeText(tr("PrimeEdit could not store your unsaved changes for recovery "
                              "(the disk may be full or the settings folder unwritable). "
                              "If you quit now, changes not yet stored for recovery are lost."));
    QPushButton *quit = box.addButton(tr("Quit and Discard Changes"),
                                      QMessageBox::DestructiveRole);
    box.setDefaultButton(QMessageBox::Cancel);
    box.setEscapeButton(QMessageBox::Cancel);
    box.exec();
    return box.clickedButton() == quit;
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    // Cancel below restarts exactly the timers that were running (R1-8).
    const bool sessionTimerWasActive = m_sessionAutosaveTimer->isActive();
    const bool draftTimerWasActive = m_draftBackupTimer->isActive();
    m_sessionAutosaveTimer->stop();  // no tick while editors are torn down
    m_draftBackupTimer->stop();
    // Notepad++ behavior: silently persist ALL unsaved documents. Quit asks
    // only when they could not be stored (spec P1.11 3.2.2). Remote files the
    // host does not have yet are settled after that (uploaded or kept).
    const bool draftsStored = Session::instance().saveUnsavedDocuments(this)
                              || confirmQuitWithoutDrafts();
    if (!draftsStored || !settleRemoteFilesBeforeQuit()) {
        event->ignore();
        if (sessionTimerWasActive) m_sessionAutosaveTimer->start();
        if (draftTimerWasActive) m_draftBackupTimer->start();
        return;
    }
    Session::instance().save(this);
    Settings::instance().save();
    m_closingAll = true;
    event->accept();
}

// ---- Reload bar (spec D8) ----

void MainWindow::onFileExternallyModified(const QString &path)
{
    Document *doc = DocumentManager::instance().findDocument(path);
    if (!doc) return;
    m_pendingReloads.insert(path);
    Editor *e = currentEditor();
    if (e && e->document() == doc) {
        showReloadBar(doc);  // a background tab gets the bar when activated
    }
}

void MainWindow::showPendingReloadBar()
{
    Editor *e = currentEditor();
    if (e && e->document() && m_pendingReloads.contains(e->document()->filePath())) {
        showReloadBar(e->document());
    }
}

void MainWindow::showReloadBar(Document *doc)
{
    const bool edited = doc->isModified();
    m_notificationBar->setProperty("reloadPath", doc->filePath());
    m_notificationBar->showChoice(
        edited ? tr("'%1' was changed by another program, and you have unsaved changes here.")
                     .arg(doc->displayName())
               : tr("'%1' was changed by another program.").arg(doc->displayName()),
        edited ? tr("Reload (discard my changes)") : tr("Reload"), tr("Keep mine"));
}

void MainWindow::onReloadAccepted()
{
    if (answerMissingBar(true)) return;  // the bar was the missing bar: Keep
    const QString path = m_notificationBar->property("reloadPath").toString();
    m_pendingReloads.remove(path);
    Document *doc = DocumentManager::instance().findDocument(path);
    if (!doc) return;
    for (Editor *e : allEditors()) {
        if (e->document() == doc) {
            reloadEditor(e);
            return;
        }
    }
}

void MainWindow::onReloadRejected()
{
    if (answerMissingBar(false)) return;  // the missing bar: Close
    // "Keep mine": the edits stay, and the next external change asks again
    m_pendingReloads.remove(m_notificationBar->property("reloadPath").toString());
}

// Reloads the document from disk and refills its editor clean, so undo cannot
// make the reloaded text look modified (D1 reload through runSyncedEdit).
bool MainWindow::reloadEditor(Editor *editor)
{
    Document *doc = editor->document();
    if (!doc->load(doc->filePath())) {
        QMessageBox::warning(this, tr("Reload"), UntrustedText::richText(tr("Could not reload '%1'.\n%2")
                                                     .arg(doc->displayName(), doc->lastError())));
        return false;
    }
    editor->runSyncedEdit(SyncTarget::Clean, [editor]() { editor->syncFromDocument(); });
    if (m_beginSelectEditor && m_beginSelectEditor->document() == doc)
        resetBeginEndSelect();  // the reload sends no textChanged; its start is stale
    m_pendingReloads.remove(doc->filePath());
    updateTabTextForDocument(doc);
    updateWindowTitle();
    updateStatusBar();
    updateMenuState();
    return true;
}
