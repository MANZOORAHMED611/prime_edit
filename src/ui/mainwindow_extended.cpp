// Extended MainWindow implementations for Notepad++ style functionality
// This file contains stub implementations for all the toolbar functions

#include "mainwindow.h"
#include "editor.h"
#include "tabwidget.h"
#include "statusbar.h"
#include "evalresultwidget.h"
#include "endpointconfigdialog.h"
#include "gitcommitdialog.h"
#include "remoteconnectiondialog.h"
#include "notificationbar.h"
#include "core/remoteconnection.h"
#include "core/document.h"
#include "core/textcodec.h"
#include "core/documentmanager.h"
#include "core/llmevaluator.h"
#include "core/islamicbridge.h"
#include "core/schemavalidator.h"
#include "core/lspmanager.h"
#include "core/lspclient.h"
#include "core/gitsafe.h"
#include <QMessageBox>
#include <QRegularExpression>
#include <QProcess>
#include <QDesktopServices>
#include <QUrl>
#include <QDir>
#include <QFileInfo>
#include <QActionGroup>
#include <QPushButton>
#include <QInputDialog>
#include <QStandardPaths>
#include <QLineEdit>
#include <QToolTip>
#include "columneditor.h"

// Line operations
void MainWindow::splitLines()
{
    Editor *editor = currentEditor();
    if (!editor) return;

    editor->insertText(QStringLiteral("\n"));
}

// View operations
void MainWindow::toggleWhitespace()
{
    Editor *editor = currentEditor();
    if (editor) {
        editor->setShowWhitespace(!editor->showWhitespace());
    }
}

void MainWindow::toggleEndOfLine()
{
    Editor *editor = currentEditor();
    if (editor) {
        editor->setShowEOL(!editor->showEOL());
    }
}

void MainWindow::toggleIndentGuide()
{
    Editor *editor = currentEditor();
    if (editor) {
        editor->setShowIndentGuide(!editor->showIndentGuide());
    }
}

void MainWindow::toggleWrapSymbol()
{
    // TODO: Implement wrap symbol toggle
    statusBar()->showMessage(tr("Toggle wrap symbol not yet implemented"), 3000);
}

void MainWindow::toggleFullScreen()
{
    if (isFullScreen()) {
        showNormal();
    } else {
        showFullScreen();
    }
}

void MainWindow::toggleDistractionFree()
{
    // Hide/show all toolbars, menus, status bar
    m_distractionFree = !m_distractionFree;

    menuBar()->setVisible(!m_distractionFree);
    statusBar()->setVisible(!m_distractionFree);

    // Hide all toolbars
    for (QToolBar *toolbar : findChildren<QToolBar*>()) {
        toolbar->setVisible(!m_distractionFree);
    }
}

void MainWindow::syncVerticalScroll()
{
    // TODO: Implement vertical scroll sync
    statusBar()->showMessage(tr("Sync vertical scroll not yet implemented"), 3000);
}

void MainWindow::syncHorizontalScroll()
{
    // TODO: Implement horizontal scroll sync
    statusBar()->showMessage(tr("Sync horizontal scroll not yet implemented"), 3000);
}

// The editor a conversion applies to, or null. A partial view holds only part
// of the file, so its encoding and line endings cannot change (D3).
Editor *MainWindow::convertibleEditor()
{
    Editor *e = currentEditor();
    if (!e || !e->document()) return nullptr;
    if (e->document()->isPartialView()) {
        showNotification(tr("%1, so its encoding and line endings cannot be changed.")
                             .arg(partialViewReason(e->document())));
        return nullptr;
    }
    if (!isConvertible(e->document())) {
        showNotification(tr("'%1' is read-only, so its encoding and line endings cannot be "
                            "changed. Use Reopen with Encoding to read it differently.")
                             .arg(e->document()->displayName()));
        return nullptr;
    }
    return e;
}

// A conversion only marks the document for a rewrite, so it is offered only
// when that rewrite can happen: not for a read-only document (lossy decode,
// partial view) nor for a file without write permission.
bool MainWindow::isConvertible(const Document *doc) const
{
    if (!doc || doc->isPartialView() || doc->isReadOnly()) return false;
    return doc->isUntitled() || QFileInfo(doc->filePath()).isWritable();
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
    // "Keep mine": the edits stay, and the next external change asks again
    m_pendingReloads.remove(m_notificationBar->property("reloadPath").toString());
}

// Reloads the document from disk and refills its editor clean, so undo cannot
// make the reloaded text look modified (D1 reload through runSyncedEdit).
bool MainWindow::reloadEditor(Editor *editor)
{
    Document *doc = editor->document();
    if (!doc->load(doc->filePath())) {
        QMessageBox::warning(this, tr("Reload"), tr("Could not reload '%1'.\n%2")
                                                     .arg(doc->displayName(), doc->lastError()));
        return false;
    }
    editor->runSyncedEdit(SyncTarget::Clean, [editor]() { editor->syncFromDocument(); });
    m_pendingReloads.remove(doc->filePath());
    updateTabTextForDocument(doc);
    updateWindowTitle();
    updateStatusBar();
    updateMenuState();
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

// Encoding operations
void MainWindow::convertToANSI()
{
    convertEncoding(QStringLiteral("ISO-8859-1"), tr("ANSI (ISO-8859-1)"));
}

void MainWindow::convertToUTF8()
{
    convertEncoding(QStringLiteral("UTF-8"), QStringLiteral("UTF-8"));
}

void MainWindow::convertToUTF8BOM()
{
    convertEncoding(QStringLiteral("UTF-8-BOM"), QStringLiteral("UTF-8-BOM"));
}

void MainWindow::convertToUCS2BE()
{
    convertEncoding(QStringLiteral("UTF-16BE-BOM"), tr("UCS-2 Big Endian with BOM (UTF-16BE-BOM)"));
}

void MainWindow::convertToUCS2LE()
{
    convertEncoding(QStringLiteral("UTF-16LE-BOM"), tr("UCS-2 Little Endian with BOM (UTF-16LE-BOM)"));
}

// ============================================================
// Encoding tools (spec D6, D11): Reopen with Encoding, the convert preflight,
// the save-time EncodeLossy dialog and the mixed-line-ending notice.
// ============================================================

namespace {

// The encodings Reopen with Encoding offers. Each goes through
// TextCodec::canonicalName, so the list uses the table spelling of spec 9.1.
const char *const kReopenEncodings[] = {
    "UTF-8", "UTF-8-BOM", "UTF-16LE", "UTF-16BE", "UTF-16LE-BOM", "UTF-16BE-BOM",
    "UTF-32LE", "UTF-32BE", "windows-1252", "ISO-8859-1", "ISO-8859-6",
    "windows-1256", "Shift_JIS",
};

QString characterCount(int n)
{
    return n == 1 ? QObject::tr("1 character") : QObject::tr("%1 characters").arg(n);
}

QString lineEndingName(Document::LineEnding ending)
{
    switch (ending) {
    case Document::Windows: return QStringLiteral("CRLF");
    case Document::ClassicMac: return QStringLiteral("CR");
    case Document::Unix: break;
    }
    return QStringLiteral("LF");
}

} // namespace

// Adds Reopen with Encoding as the first Encoding-menu item and makes the
// "Encode in ..." items track the current document (setupMenus gave each its
// encoding name as data).
void MainWindow::setupEncodingTools()
{
    QAction *first = m_encodingMenu->actions().value(0);
    m_reopenEncodingAction = new QAction(tr("Reopen with Encoding..."), this);
    m_reopenEncodingAction->setToolTip(tr("Decode the file's bytes again with an encoding you choose"));
    connect(m_reopenEncodingAction, &QAction::triggered, this, &MainWindow::reopenWithEncoding);
    m_encodingMenu->insertAction(first, m_reopenEncodingAction);
    m_encodingMenu->insertSeparator(first);
    for (QAction *action : m_encodingMenu->actions()) {
        if (action->data().isNull()) continue;
        action->setData(TextCodec::canonicalName(action->data().toString()));
        action->setCheckable(true);
        // Optional: a windows-1252 or Shift_JIS file has no matching item
        if (action->actionGroup())
            action->actionGroup()->setExclusionPolicy(QActionGroup::ExclusionPolicy::ExclusiveOptional);
    }
    setupCharacterSetsMenu();
    // The lossy-load notification's button reopens the document it named
    connect(m_notificationBar, &NotificationBar::actionTriggered, this, [this]() {
        const QString path = m_notificationBar->property("reopenPath").toString();
        if (!path.isEmpty() && activateOpenEditor(path)) reopenWithEncoding();
    });
}

// Checks the item whose encoding name equals the current document's, and
// enables the conversions only when the document can be converted.
void MainWindow::syncEncodingMenu(bool convertible)
{
    if (!m_encodingMenu) return;
    Editor *e = currentEditor();
    const Document *doc = e ? e->document() : nullptr;
    const QString current = doc ? doc->encoding() : QString();
    for (QAction *action : m_encodingMenu->actions()) {
        if (!action->isCheckable()) continue;
        action->setEnabled(convertible);
        action->setChecked(action->data().toString() == current);
    }
    if (m_reopenEncodingAction)
        m_reopenEncodingAction->setEnabled(doc && !doc->isUntitled() && !doc->isPartialView());
}

QStringList MainWindow::reopenEncodingNames() const
{
    QStringList names;
    for (const char *name : kReopenEncodings) {
        const QString canonical = TextCodec::canonicalName(QString::fromLatin1(name));
        if (!canonical.isEmpty() && !names.contains(canonical)) names << canonical;
    }
    return names;
}

// The current editor when its file can be decoded again: saved, not a
// LargeFile view, and either unmodified or the user agreed to discard the
// changes.
Editor *MainWindow::reopenableEditor()
{
    Editor *e = currentEditor();
    Document *doc = e ? e->document() : nullptr;
    if (!doc || doc->isUntitled()) {
        showNotification(tr("Reopen with Encoding needs a saved file."));
        return nullptr;
    }
    if (doc->isPartialView()) {  // every view kind but Editable (B19)
        showNotification(largeFileRefusal(tr("Reopen with Encoding")));
        return nullptr;
    }
    if (doc->isModified()
        && QMessageBox::question(this, tr("Reopen with Encoding"),
                                 tr("Reopening '%1' discards your unsaved changes. Continue?")
                                     .arg(doc->displayName()),
                                 QMessageBox::Discard | QMessageBox::Cancel,
                                 QMessageBox::Cancel) != QMessageBox::Discard) {
        return nullptr;
    }
    return e;
}

void MainWindow::reopenWithEncoding()
{
    Editor *e = reopenableEditor();
    if (!e) return;
    Document *doc = e->document();
    const QStringList names = reopenEncodingNames();
    bool ok = false;
    const QString name = QInputDialog::getItem(
        this, tr("Reopen with Encoding"), tr("Decode '%1' as:").arg(doc->displayName()),
        names, qMax(0, names.indexOf(doc->encoding())), false, &ok);
    if (ok) reopenEditorWithEncoding(e, name);
}

// A reload, not a conversion: the file's bytes are decoded again and the
// editor is refilled clean (D8 reload contract: runSyncedEdit(Clean)).
void MainWindow::reopenEditorWithEncoding(Editor *editor, const QString &name)
{
    Document *doc = editor->document();
    if (!doc->reloadWithEncoding(name)) {
        QMessageBox::warning(this, tr("Reopen with Encoding"),
                             tr("Could not reopen '%1' as %2.").arg(doc->displayName(), name));
        return;
    }
    editor->runSyncedEdit(SyncTarget::Clean, [editor]() { editor->syncFromDocument(); });
    m_statusBar->updateFromEditor(editor);
    updateMenuState();
    updateWindowTitle();
    if (doc->wasDecodedLossily()) {
        showReopenNotice(doc);
    } else {
        showNotification(tr("Reopened '%1' as %2.").arg(doc->displayName(), doc->encoding()));
    }
}

void MainWindow::showOpenNotices(Document *doc)
{
    if (doc->isPartialView()) {
        showNotification(partialViewNotice(doc));
    } else if (doc->wasDecodedLossily()) {
        showReopenNotice(doc);
    } else if (doc->isReadOnly() && !QFileInfo(doc->filePath()).isWritable()) {
        showNotification(tr("'%1' is read-only: you do not have permission to write to it.")
                             .arg(doc->displayName()));
    }
}

void MainWindow::showReopenNotice(Document *doc)
{
    m_notificationBar->setProperty("reopenPath", doc->filePath());
    m_notificationBar->showAction(
        tr("'%1' does not decode exactly as %2, so it is read-only to protect the file. "
           "If the text looks wrong, reopen it with the right encoding.")
            .arg(doc->displayName(), doc->encoding()),
        tr("Reopen with Encoding..."));
}

// Asks what to do with characters the target encoding cannot hold. Names the
// count and the first 5 positions as line:column (spec D6).
MainWindow::UnmappableChoice MainWindow::askUnmappable(Editor *editor, const QString &encoding,
                                                       const QList<int> &positions, bool offerUtf8)
{
    QStringList where;
    for (int i = 0; i < qMin(5, int(positions.size())); ++i) {
        const int line = editor->lineFromPosition(positions[i]);
        where << QStringLiteral("%1:%2").arg(line).arg(positions[i] - editor->positionFromLine(line) + 1);
    }
    QMessageBox box(QMessageBox::Warning, tr("Characters Cannot Be Encoded"),
                    tr("%1 cannot be written in %2. First positions (line:column): %3.")
                        .arg(characterCount(int(positions.size())), encoding, where.join(QStringLiteral(", "))),
                    QMessageBox::Cancel, this);
    QPushButton *replace = box.addButton(
        tr("Replace %1 with ?").arg(characterCount(int(positions.size()))), QMessageBox::DestructiveRole);
    QPushButton *utf8 = offerUtf8 ? box.addButton(tr("Save as UTF-8"), QMessageBox::AcceptRole) : nullptr;
    box.setDefaultButton(QMessageBox::Cancel);
    box.exec();
    if (box.clickedButton() == replace) return UnmappableChoice::Replace;
    if (utf8 && box.clickedButton() == utf8) return UnmappableChoice::SaveUtf8;
    return UnmappableChoice::Cancel;
}

// One undoable edit that puts ? at each unmappable position, so the user sees
// exactly what will be written. A surrogate pair becomes a single ?.
void MainWindow::replaceUnmappable(Editor *editor, const QList<int> &positions)
{
    editor->replaceCharacters(positions, QStringLiteral("?"));
}

// Convert preflight: encode first, and change the encoding only when nothing
// would be lost or the user chose to replace the unmappable characters.
void MainWindow::convertEncoding(const QString &name, const QString &label)
{
    Editor *e = convertibleEditor();
    if (!e) return;
    const QString encoding = TextCodec::canonicalName(name);
    const EncodeResult encoded = TextCodec::encode(e->rawText(), encoding);
    if (!encoded.unmappable.isEmpty()) {
        if (askUnmappable(e, encoding, encoded.unmappable, false) != UnmappableChoice::Replace) {
            updateMenuState();  // the click checked the item; put the check back
            return;
        }
        replaceUnmappable(e, encoded.unmappable);
    }
    e->document()->setEncoding(encoding);
    m_statusBar->updateFromEditor(e);
    updateMenuState();
    statusBar()->showMessage(tr("Encoding changed to %1").arg(label), 3000);
}

// Save-time EncodeLossy (spec D6): Save as UTF-8, Replace N characters, or
// Cancel. The file is untouched until one of the first two succeeds.
bool MainWindow::resolveEncodeLossy(Editor *editor, const QString &path)
{
    Document *doc = editor->document();
    const EncodeResult encoded = TextCodec::encode(editor->rawText(), doc->encoding());
    if (encoded.unmappable.isEmpty()) {
        reportSaveFailure(doc, SaveResult::EncodeLossy);
        return false;
    }
    const UnmappableChoice choice = askUnmappable(editor, doc->encoding(), encoded.unmappable, true);
    if (choice == UnmappableChoice::Cancel) return false;
    if (choice == UnmappableChoice::SaveUtf8) {
        doc->setEncoding(TextCodec::canonicalName(QStringLiteral("UTF-8")));
    } else {
        replaceUnmappable(editor, encoded.unmappable);
    }
    editor->syncToDocument();
    const SaveResult retry = doc->saveAs(path);
    if (retry != SaveResult::Ok) {
        reportSaveFailure(doc, retry);
        return false;
    }
    return true;
}

// D11: a file loaded with mixed line endings is saved with its majority
// ending. Say so once per document, at its first save.
void MainWindow::noteMixedLineEndings(Document *doc)
{
    if (!doc->hadMixedLineEndings() || doc->property("mixedEndingNoticeShown").toBool()) return;
    doc->setProperty("mixedEndingNoticeShown", true);
    showNotification(tr("Mixed line endings in '%1' will be saved as %2.")
                         .arg(doc->displayName(), lineEndingName(doc->lineEnding())));
}

// Line ending operations
void MainWindow::convertToWindows()
{
    Editor *e = convertibleEditor();
    if (!e) return;
    e->document()->setLineEnding(Document::Windows);
    m_statusBar->updateFromEditor(e);
    statusBar()->showMessage(tr("Line ending changed to Windows (CRLF)"), 3000);
}

void MainWindow::convertToUnix()
{
    Editor *e = convertibleEditor();
    if (!e) return;
    e->document()->setLineEnding(Document::Unix);
    m_statusBar->updateFromEditor(e);
    statusBar()->showMessage(tr("Line ending changed to Unix (LF)"), 3000);
}

void MainWindow::convertToMac()
{
    Editor *e = convertibleEditor();
    if (!e) return;
    e->document()->setLineEnding(Document::ClassicMac);
    m_statusBar->updateFromEditor(e);
    statusBar()->showMessage(tr("Line ending changed to Mac (CR)"), 3000);
}

// Bookmark operations
void MainWindow::toggleBookmark()
{
    Editor *e = currentEditor();
    if (e) e->toggleBookmark(e->currentLine());
}

void MainWindow::nextBookmark()
{
    Editor *e = currentEditor();
    if (e) e->nextBookmark();
}

void MainWindow::previousBookmark()
{
    Editor *e = currentEditor();
    if (e) e->previousBookmark();
}

void MainWindow::clearAllBookmarks()
{
    Editor *e = currentEditor();
    if (e) e->clearBookmarks();
}

// Folding operations
void MainWindow::foldAll()
{
    Editor *e = currentEditor();
    if (e) e->foldAll();
}

void MainWindow::unfoldAll()
{
    Editor *e = currentEditor();
    if (e) e->unfoldAll();
}

void MainWindow::toggleFold()
{
    Editor *e = currentEditor();
    if (e) e->toggleFoldAtCursor();
}

void MainWindow::foldCurrentLevel()
{
    Editor *e = currentEditor();
    if (e) e->foldAt(e->currentLine() - 1);
}

void MainWindow::unfoldCurrentLevel()
{
    Editor *e = currentEditor();
    if (e) e->unfoldAt(e->currentLine() - 1);
}

// Document/Tab operations
void MainWindow::closeOtherTabs()
{
    TabWidget *tw = activeTabWidget();
    int current = tw->currentIndex();

    // Close tabs after current
    for (int i = tw->count() - 1; i > current; --i) {
        closeFile(i);
    }

    // Close tabs before current
    for (int i = current - 1; i >= 0; --i) {
        closeFile(i);
    }
}

void MainWindow::closeTabsToRight()
{
    TabWidget *tw = activeTabWidget();
    int current = tw->currentIndex();

    for (int i = tw->count() - 1; i > current; --i) {
        closeFile(i);
    }
}

void MainWindow::closeTabsToLeft()
{
    TabWidget *tw = activeTabWidget();
    int current = tw->currentIndex();

    // Close tabs at index 0 repeatedly (each close shifts remaining tabs left)
    for (int i = 0; i < current; ++i) {
        closeFile(0);
    }
}

// The same Editor widget moves to the other pane: its Document, buffer and
// undo history go with it (C6), and callers holding the Editor keep a valid
// pointer, which test_t3_1_split and test_t3_2_save_ui rely on (SB5).
void MainWindow::moveToOtherView()
{
    TabWidget *source = activeTabWidget();
    if (!source || source->count() == 0) return;

    int idx = source->currentIndex();
    Editor *editor = qobject_cast<Editor*>(source->widget(idx));
    if (!editor) return;

    // Ensure split exists
    if (!isSplit()) {
        splitView(Qt::Horizontal);
    }

    TabWidget *target = inactiveTabWidget();
    if (!target) return;

    QString title = source->tabText(idx);
    QIcon icon = source->tabIcon(idx);
    source->removeTab(idx);

    int newIdx = target->addTab(editor, icon, title);
    target->setCurrentIndex(newIdx);

    checkUnsplitNeeded();  // an unsplit refreshes for the current editor itself
    if (isSplit()) {
        focusCurrentEditorIn(target);
        onTabChanged(target->currentIndex());  // status bar and panels (B6)
    }
}

void MainWindow::previousTab()
{
    TabWidget *tw = activeTabWidget();
    int current = tw->currentIndex();
    if (current > 0) {
        tw->setCurrentIndex(current - 1);
    } else {
        tw->setCurrentIndex(tw->count() - 1);
    }
}

void MainWindow::nextTab()
{
    TabWidget *tw = activeTabWidget();
    int current = tw->currentIndex();
    if (current < tw->count() - 1) {
        tw->setCurrentIndex(current + 1);
    } else {
        tw->setCurrentIndex(0);
    }
}

// Column/Selection operations
void MainWindow::columnMode()
{
    // TODO: Implement column mode
    statusBar()->showMessage(tr("Column mode not yet implemented"), 3000);
}

void MainWindow::columnEditor()
{
    Editor *editor = currentEditor();
    if (!editor) return;

    ColumnEditor dialog(this);
    if (dialog.exec() != QDialog::Accepted) return;

    if (!editor->isColumnSelectionActive()) {
        if (!editor->hasSelection()) {
            statusBar()->showMessage(
                tr("No column selection active. Use Alt+Click+Drag to select columns."), 3000);
            return;
        }
    }

    if (dialog.mode() == ColumnEditor::TextMode) {
        editor->insertTextAtColumn(dialog.text());
    } else {
        int num = dialog.initialNumber();
        int inc = dialog.increaseBy();
        bool zeros = dialog.leadingZeros();
        editor->insertNumbersAtColumn(num, inc, zeros);
    }
    editor->clearColumnSelection();
}

void MainWindow::beginEndSelect()
{
    // TODO: Implement begin/end select
    statusBar()->showMessage(tr("Begin/End select not yet implemented"), 3000);
}

void MainWindow::launchInTerminal()
{
    Editor *editor = currentEditor();
    if (!editor || !editor->document()) return;
    QString dir = QFileInfo(editor->document()->filePath()).absolutePath();
    if (dir.isEmpty()) dir = QDir::homePath();
    QProcess::startDetached("x-terminal-emulator", QStringList(), dir);
}

void MainWindow::openContainingFolder()
{
    Editor *editor = currentEditor();
    if (!editor || !editor->document()) return;
    QString dir = QFileInfo(editor->document()->filePath()).absolutePath();
    if (!dir.isEmpty()) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
    }
}

void MainWindow::updateWindowMenu()
{
    m_windowMenu->clear();
    for (int i = 0; i < m_tabWidget->count(); ++i) {
        QString title = m_tabWidget->tabText(i);
        QAction *action = m_windowMenu->addAction(title);
        action->setCheckable(true);
        action->setChecked(i == m_tabWidget->currentIndex());
        connect(action, &QAction::triggered, this, [this, i]() { m_tabWidget->setCurrentIndex(i); });
    }
}

void MainWindow::switchToTab(int index)
{
    if (index >= 0 && index < m_tabWidget->count()) {
        m_tabWidget->setCurrentIndex(index);
    }
}

void MainWindow::toggleAlwaysOnTop()
{
    Qt::WindowFlags flags = windowFlags();
    if (flags & Qt::WindowStaysOnTopHint) {
        setWindowFlags(flags & ~Qt::WindowStaysOnTopHint);
    } else {
        setWindowFlags(flags | Qt::WindowStaysOnTopHint);
    }
    show();
}

void MainWindow::showSummary()
{
    Editor *editor = currentEditor();
    if (!editor) return;
    // Lines and characters come from the buffer. Counting words needs the
    // whole text, which a LargeFile view never builds (spec 3.8.8, B3).
    const QString words = isLargeFileView(editor)
        ? tr("not counted for large-file views")
        : QString::number(editor->rawText().split(QRegularExpression("\\s+"), Qt::SkipEmptyParts).count());
    QMessageBox::information(this, tr("Summary"),
        tr("Lines: %1\nWords: %2\nCharacters: %3")
            .arg(editor->lineCount()).arg(words).arg(editor->textLength()));
}

// --- LSP Operations ---

void MainWindow::gotoDefinition()
{
    Editor *e = currentEditor();
    if (e) e->requestGotoDefinition();
}

void MainWindow::findReferences()
{
    Editor *e = currentEditor();
    if (!e || !e->document()) return;

    QString lang = e->document()->language();
    LSPClient *client =
        LSPManager::instance().clientForLanguage(lang);
    if (!client || !client->isInitialized()) return;

    int line = e->currentLine() - 1;
    int col = e->currentColumn() - 1;
    QString uri = QStringLiteral("file://") + e->document()->filePath();
    client->references(uri, line, col);
}

void MainWindow::renameSymbol()
{
    Editor *e = currentEditor();
    if (!e || !e->document()) return;

    QString oldName = e->wordUnderCursor();

    bool ok = false;
    QString newName = QInputDialog::getText(
        this, tr("Rename Symbol"), tr("New name:"),
        QLineEdit::Normal, oldName, &ok);
    if (!ok || newName.isEmpty() || newName == oldName) return;

    QString lang = e->document()->language();
    LSPClient *client =
        LSPManager::instance().clientForLanguage(lang);
    if (!client || !client->isInitialized()) return;

    int line = e->currentLine() - 1;
    int col = e->currentColumn() - 1;
    QString uri = QStringLiteral("file://") + e->document()->filePath();
    client->rename(uri, line, col, newName);
}

// ============================================================
// LLM Block Evaluation
// ============================================================

void MainWindow::evaluateSelection()
{
    Editor *e = currentEditor();
    if (!e) return;

    // Only one stream selection is evaluated: its range is where the result
    // goes, and a column or multiple selection has no single range.
    const bool single = !e->isColumnSelectionActive() && !e->hasMultipleCursors();
    QString selectedText = single ? e->selectedText() : QString();
    if (selectedText.isEmpty()) {
        statusBar()->showMessage(single ? tr("No text selected for evaluation")
                                        : tr("Evaluate Selection needs a single selection"), 5000);
        return;
    }

    m_evalOriginalText = selectedText;
    m_evalRange = e->selectionRange();
    m_evalRangeText = e->textInRange(m_evalRange.first, m_evalRange.second);
    // QWidget emits destroyed() before QPointer clears, so the handler
    // must not read m_evalEditor; one connection, to the current target.
    m_evalEditor = e;
    disconnect(m_evalEditorClosed);
    m_evalEditorClosed = connect(e, &QObject::destroyed, this, [this]() {
        m_evalEditor = nullptr;
        m_evaluator->cancel();
    });

    if (!m_evalResult) {
        m_evalResult = new EvalResultWidget(e);
        connect(m_evalResult, &EvalResultWidget::accepted,
                this, &MainWindow::onEvalAccepted);
        connect(m_evalResult, &EvalResultWidget::rejected,
                this, &MainWindow::onEvalRejected);
    } else {
        m_evalResult->setParent(e);
    }

    QRect selRect = e->caretRect();
    m_evalResult->move(selRect.left(), selRect.bottom() + 10);
    m_evalResult->resize(
        e->width() - selRect.left() - 20, 250);
    m_evalResult->showLoading();

    EvalEndpoint endpoint = LLMEvaluator::loadEndpoint();
    m_evaluator->evaluate(selectedText, endpoint);
}

void MainWindow::onEvalResult(const QString &result)
{
    // The evaluated editor closed: the result belongs to no open tab.
    if (!m_evalEditor || !m_evalResult) return;
    m_evalResult->showResult(m_evalOriginalText, result);
}

// The result replaces the evaluated range in the evaluated editor, wherever
// its caret is and whichever tab is current by now. If that text was edited
// meanwhile, the result is not applied.
void MainWindow::onEvalAccepted(const QString &result)
{
    Editor *e = m_evalEditor;
    const auto [start, end] = m_evalRange;
    if (e && e->textInRange(start, end) == m_evalRangeText)
        e->replaceRange(start, end, result, false);
    else if (e)
        statusBar()->showMessage(tr("The evaluated text changed; result not applied"), 5000);
    m_evalEditor = nullptr;
    if (m_evalResult) m_evalResult->hide();
}

void MainWindow::onEvalRejected()
{
    m_evalEditor = nullptr;
    if (m_evalResult) m_evalResult->hide();
    m_evaluator->cancel();
}

void MainWindow::configureEndpoint()
{
    EndpointConfigDialog dialog(this);
    dialog.setEndpoint(LLMEvaluator::loadEndpoint());
    if (dialog.exec() == QDialog::Accepted) {
        LLMEvaluator::saveEndpoint(dialog.endpoint());
        statusBar()->showMessage(
            tr("Endpoint configuration saved"), 3000);
    }
}

// --- Islamic Knowledge Integration ---

void MainWindow::validateHadith()
{
    Editor *e = currentEditor();
    if (!e) return;

    // The selection, else the current line (without the U+2029 the old
    // QTextBlock selection put before every line but the first).
    QString text = e->selectedText();
    if (text.isEmpty()) {
        text = e->lineText(e->currentLine());
    }

    if (text.isEmpty()) return;

    if (!m_islamicBridge) {
        m_islamicBridge = new IslamicBridge(this);
        connect(m_islamicBridge, &IslamicBridge::hadithValidated,
                this, &MainWindow::onHadithValidated);
    }

    statusBar()->showMessage(tr("Validating hadith..."), 0);
    m_islamicBridge->validateHadith(text);
}

void MainWindow::onHadithValidated(const HadithValidation &result)
{
    if (!result.error.isEmpty()) {
        statusBar()->showMessage(
            tr("Hadith validation error: %1")
                .arg(result.error), 5000);
        return;
    }

    QString message;
    if (result.isValid) {
        message = tr("VALID — %1 | Source: %2 | Grading: %3 by %4")
            .arg(result.hadithText.left(50),
                 result.source,
                 result.grading,
                 result.gradingAuthority);
    } else {
        message = tr("NOT VERIFIED — Hadith text could not be "
                      "validated against known collections");
    }

    // Show as tooltip at cursor position
    Editor *e = currentEditor();
    if (e) {
        QToolTip::showText(
            e->mapToGlobal(e->caretRect().bottomLeft()),
            message, e, QRect(), 10000);
    }
    statusBar()->showMessage(message, 10000);
}

void MainWindow::loadSchemaForDocument()
{
    Editor *e = currentEditor();
    if (!e || !e->document()) return;

    QString filePath = e->document()->filePath();
    if (filePath.isEmpty()) return;

    QFileInfo fi(filePath);
    QString dirName = fi.absoluteDir().dirName();
    QString parentDir =
        QFileInfo(fi.absoluteDir().absolutePath()).dir().dirName();

    // Detect yameen-treatise pipeline files
    bool isYameen =
        filePath.endsWith(".treatise") ||
        filePath.endsWith(".hadith") ||
        dirName == "manuscripts" ||
        parentDir == "yameen-publications" ||
        QFile::exists(
            fi.absoluteDir().filePath("manuscript.yaml")) ||
        QFile::exists(
            fi.absoluteDir().filePath("treatise.yaml"));

    if (isYameen) {
        if (!m_schemaValidator) {
            m_schemaValidator = new SchemaValidator(this);
        }
        m_schemaValidator->loadSchemaFromJson(
            SchemaValidator::hadithSchema());
        validateCurrentDocument();

        if (!m_islamicBridge) {
            m_islamicBridge = new IslamicBridge(this);
            connect(m_islamicBridge,
                    &IslamicBridge::hadithValidated,
                    this, &MainWindow::onHadithValidated);
            m_islamicBridge->testConnection();
        }

        statusBar()->showMessage(
            tr("Yameen Publications pipeline detected"
               " — Islamic schema active"), 5000);
    }
}

void MainWindow::validateCurrentDocument()
{
    if (!m_schemaValidator || !m_schemaValidator->hasSchema())
        return;

    Editor *e = currentEditor();
    if (!e) return;

    QString text = e->rawText();
    QVector<SchemaViolation> violations = m_schemaValidator->validate(text);

    // Update status bar with validation results
    if (violations.isEmpty()) {
        statusBar()->showMessage(tr("Schema: All clear"), 5000);
    } else {
        int errors = 0, warnings = 0;
        for (const auto &v : violations) {
            if (v.severity == SchemaViolation::Error) errors++;
            else if (v.severity == SchemaViolation::Warning) warnings++;
        }
        statusBar()->showMessage(
            QString("Schema: %1 errors, %2 warnings").arg(errors).arg(warnings), 10000);
    }
}

// ============================================================
// Git operations
// ============================================================

void MainWindow::gitCommit()
{
    // Determine repo path from current file or working directory
    QString repoPath;
    Editor *editor = currentEditor();
    if (editor && editor->document() &&
        !editor->document()->filePath().isEmpty()) {
        QFileInfo fi(editor->document()->filePath());
        repoPath = fi.absolutePath();
    } else {
        repoPath = QDir::currentPath();
    }

    // Resolve actual git root
    QProcess proc;
    proc.setWorkingDirectory(repoPath);
    proc.start("git", {"rev-parse", "--show-toplevel"});
    proc.waitForFinished(3000);
    if (proc.exitCode() != 0) {
        QMessageBox::warning(this, tr("Git"),
                             tr("Not inside a Git repository."));
        return;
    }
    repoPath = QString::fromUtf8(proc.readAllStandardOutput()).trimmed();

    auto *dialog = new GitCommitDialog(repoPath, this);
    connect(dialog, &GitCommitDialog::commitCreated,
            this, [this](const QString &hash, const QString &message) {
        statusBar()->showMessage(
            tr("Committed %1: %2").arg(hash, message), 5000);
        updateGitBranch();
    });
    dialog->exec();
    dialog->deleteLater();
}

void MainWindow::gitBranchSwitch()
{
    // Determine repo path
    QString repoPath;
    Editor *editor = currentEditor();
    if (editor && editor->document() &&
        !editor->document()->filePath().isEmpty()) {
        QFileInfo fi(editor->document()->filePath());
        repoPath = fi.absolutePath();
    } else {
        repoPath = QDir::currentPath();
    }

    QProcess proc;
    proc.setWorkingDirectory(repoPath);
    proc.start("git", {"rev-parse", "--show-toplevel"});
    proc.waitForFinished(3000);
    if (proc.exitCode() != 0) {
        QMessageBox::warning(this, tr("Git"),
                             tr("Not inside a Git repository."));
        return;
    }
    repoPath = QString::fromUtf8(proc.readAllStandardOutput()).trimmed();

    // Get branch list
    proc.setWorkingDirectory(repoPath);
    proc.start("git", {"branch", "--list", "--format=%(refname:short)"});
    proc.waitForFinished(5000);
    QStringList branches = QString::fromUtf8(proc.readAllStandardOutput())
                               .trimmed().split('\n', Qt::SkipEmptyParts);

    if (branches.isEmpty()) {
        QMessageBox::information(this, tr("Git"),
                                 tr("No branches found."));
        return;
    }

    // Get current branch for pre-selection
    proc.start("git", {"rev-parse", "--abbrev-ref", "HEAD"});
    proc.waitForFinished(3000);
    QString currentBranch =
        QString::fromUtf8(proc.readAllStandardOutput()).trimmed();

    bool ok;
    QString selected = QInputDialog::getItem(
        this, tr("Switch Branch"), tr("Select branch:"),
        branches, branches.indexOf(currentBranch), false, &ok);

    if (!ok || selected.isEmpty() || selected == currentBranch)
        return;

    proc.start("git", {"checkout", selected});
    proc.waitForFinished(10000);

    if (proc.exitCode() != 0) {
        QString err = QString::fromUtf8(proc.readAllStandardError());
        QMessageBox::warning(this, tr("Git"),
                             tr("Failed to switch branch:\n%1").arg(err));
    } else {
        statusBar()->showMessage(
            tr("Switched to branch: %1").arg(selected), 5000);
        updateGitBranch();
    }
}

void MainWindow::updateGitBranch()
{
    if (!m_gitBranchLabel) return;

    // Determine repo path
    QString repoPath;
    Editor *editor = currentEditor();
    if (editor && editor->document() &&
        !editor->document()->filePath().isEmpty()) {
        QFileInfo fi(editor->document()->filePath());
        repoPath = fi.absolutePath();
    } else {
        repoPath = QDir::currentPath();
    }

    // Runs on every tab switch, so it goes through GitSafe like the gutter.
    QByteArray out;
    if (GitSafe::run(repoPath, {"rev-parse", "--abbrev-ref", "HEAD"}, &out, 3000) == 0) {
        QString branch = QString::fromUtf8(out).trimmed();
        m_gitBranchLabel->setText(branch);
        m_gitBranchLabel->setToolTip(tr("Git branch: %1").arg(branch));
        m_gitBranchLabel->show();
    } else {
        m_gitBranchLabel->hide();
    }
}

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
