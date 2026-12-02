// Files that disappear outside PrimeEdit (spec 2026-12-02-folder-pane-stage2,
// §3.6; C5, C6). DocumentManager rechecks a missing path after 250 ms and
// emits fileMissing; the window then shows "no longer exists on disk" with
// Keep and Close, never a Reload. The window also checks its documents when
// it regains focus and on every tab activation (R1-3), because the watcher
// says nothing when a parent folder is renamed or trashed.
#include "mainwindow.h"
#include "editor.h"
#include "notificationbar.h"
#include "core/document.h"
#include "core/documentmanager.h"

#include <QGuiApplication>
#include <QPointer>

void MainWindow::setupMissingFiles()
{
    DocumentManager &manager = DocumentManager::instance();
    connect(&manager, &DocumentManager::fileMissing, this, &MainWindow::onFileMissing);
    connect(&manager, &DocumentManager::documentClosed, this, [this](Document *doc) {
        const auto owed = m_pendingMissing.constFind(doc->filePath());
        if (owed != m_pendingMissing.cend()) m_pendingMissing.erase(owed);
    });
    connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
        if (state == Qt::ApplicationActive) checkOpenDocumentsMissing();
    });
}

// One bar per path (fileMissing can repeat until the user answers). A
// background tab gets it when activated, as the reload bar does; a reload
// still owed for the path can only fail now, so it is dropped.
void MainWindow::onFileMissing(const QString &path)
{
    Document *doc = DocumentManager::instance().findDocument(path);
    if (!doc || doc->isMissingOnDisk()) return;
    const auto owed = m_pendingReloads.constFind(path);
    if (owed != m_pendingReloads.cend()) m_pendingReloads.erase(owed);
    m_pendingMissing.insert(path);
    Editor *editor = currentEditor();
    if (editor && editor->document() == doc) showMissingBar(doc);
}

// A partial view or a read-only document can never be saved back, so its
// bar says so, with the Save As advice only where Save As is allowed (R1-4).
void MainWindow::showMissingBar(Document *doc)
{
    QString text = tr("'%1' no longer exists on disk.").arg(doc->displayName());
    if (doc->isPartialView())
        text += QLatin1Char(' ') + tr("This view cannot be saved back.");
    else if (doc->isReadOnly())
        text += QLatin1Char(' ') + tr("This view cannot be saved back; use Save As to keep a copy.");
    m_missingBarMessage = text;
    m_notificationBar->setProperty("missingPath", doc->filePath());
    m_notificationBar->setProperty("reloadPath", QString());
    m_notificationBar->showChoice(text, tr("Keep"), tr("Close"));
}

void MainWindow::showPendingMissingBar()
{
    Editor *editor = currentEditor();
    Document *doc = editor ? editor->document() : nullptr;
    if (doc && !doc->isMissingOnDisk() && m_pendingMissing.contains(doc->filePath()))
        showMissingBar(doc);
}

// The bar's accepted (Keep) and rejected (Close) are shared with the reload
// bar: the answer is the missing bar's only while its own message is the one
// on the bar. Returns false for any other question.
bool MainWindow::answerMissingBar(bool keep)
{
    const QString path = m_notificationBar->property("missingPath").toString();
    if (path.isEmpty() || m_notificationBar->message() != m_missingBarMessage) return false;
    m_notificationBar->setProperty("missingPath", QString());
    m_missingBarMessage.clear();
    const auto owed = m_pendingMissing.constFind(path);
    if (owed != m_pendingMissing.cend()) m_pendingMissing.erase(owed);
    QPointer<Document> doc = DocumentManager::instance().findDocument(path);
    if (!doc) return true;
    if (!keep) {
        closeViewsOf(doc);  // a modified document is asked about by closeTab
        return true;
    }
    // Keep: the flag makes a normal document modified, so its text is cached
    // as a draft and closing asks; it also drops the watch. Partial views and
    // read-only documents are flagged only (the bar is not shown again).
    doc->markMissingOnDisk();
    updateTabTextForDocument(doc);
    updateWindowTitle();
    saveSessionAndDraftsNow();
    return true;
}

// The focus and activation route: stat every open document with a path that
// is not already missing; DocumentManager rechecks after 250 ms (R2-2).
void MainWindow::checkOpenDocumentsMissing()
{
    QList<Document *> seen;
    for (Editor *editor : allEditors()) {
        Document *doc = editor->document();
        if (!doc || seen.contains(doc) || doc->isUntitled() || doc->isMissingOnDisk()) continue;
        seen.append(doc);
        DocumentManager::instance().checkMissing(doc);
    }
}

void MainWindow::noteTabActivated()
{
    checkOpenDocumentsMissing();
    showPendingMissingBar();
}
