// View toggles, bookmarks, folding, tab and split commands, column editing,
// the Run and Window menus' commands, Summary and the LSP commands.

#include "mainwindow.h"
#include "editor.h"
#include "tabwidget.h"
#include "core/document.h"
#include "core/lspmanager.h"
#include "core/lspclient.h"
#include "columneditor.h"
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QInputDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QProcess>
#include <QRegularExpression>
#include <QUrl>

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

// View > Show Wrap Symbol: window state, on every editor of both panes
// (new editors take it in prepareNppViewState).
void MainWindow::toggleWrapSymbol()
{
    for (Editor *editor : allEditors())
        applyWrapSymbol(editor);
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

// View > Synchronize Vertical/Horizontal Scrolling, toggled. The panes keep
// the offset they have when it is turned on: mirrorScroll moves the other pane
// by each scroll's delta while the action is checked.
void MainWindow::syncVerticalScroll()
{
    statusBar()->showMessage(m_syncVScrollAction && m_syncVScrollAction->isChecked()
                                 ? tr("Vertical scrolling synchronized")
                                 : tr("Vertical scrolling no longer synchronized"), 3000);
}

void MainWindow::syncHorizontalScroll()
{
    statusBar()->showMessage(m_syncHScrollAction && m_syncHScrollAction->isChecked()
                                 ? tr("Horizontal scrolling synchronized")
                                 : tr("Horizontal scrolling no longer synchronized"), 3000);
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

// Toggle Current Fold and Fold/Unfold Current Level act on the caret line
// when it is a fold header, else on the block enclosing it (Notepad++).
void MainWindow::toggleFold()
{
    Editor *e = currentEditor();
    if (e) e->toggleFoldAtCursor();
}

void MainWindow::foldCurrentLevel()
{
    Editor *e = currentEditor();
    if (e) e->foldAt(e->foldHeaderFor(e->currentLine() - 1));
}

void MainWindow::unfoldCurrentLevel()
{
    Editor *e = currentEditor();
    if (e) e->unfoldAt(e->foldHeaderFor(e->currentLine() - 1));
}

// Document/Tab operations: each stops at the first Cancel (Notepad++).
void MainWindow::closeOtherTabs()
{
    TabWidget *tw = activeTabWidget();
    closeTabsInPane(tw, tw->currentIndex(), CloseScope::Others);
}

void MainWindow::closeTabsToRight()
{
    TabWidget *tw = activeTabWidget();
    closeTabsInPane(tw, tw->currentIndex(), CloseScope::Right);
}

void MainWindow::closeTabsToLeft()
{
    TabWidget *tw = activeTabWidget();
    closeTabsInPane(tw, tw->currentIndex(), CloseScope::Left);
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
    pinPreviewTab(editor);  // never a second preview in the target pane (C2)

    // Notepad++ closes the view the move emptied, either one. Pane 1's tabs
    // are the single view's, so pane 2's documents move back into it.
    if (source == m_tabWidget && source->count() == 0) {
        unsplit();
        m_tabWidget->setCurrentWidget(editor);
        focusCurrentEditorIn(m_tabWidget);
        return;
    }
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
void MainWindow::columnEditor()
{
    Editor *editor = writableEditor();  // refused before the dialog opens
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

// Edit > Begin/End Select (Notepad++): the first call records the caret as
// the anchor, the second selects from it to the caret. An edit of that
// document, or a call in another one, starts over.
void MainWindow::beginEndSelect()
{
    Editor *e = currentEditor();
    if (!e) return;
    if (m_beginSelectEditor != e || m_beginSelectAnchor < 0) {
        resetBeginEndSelect();
        m_beginSelectEditor = e;
        m_beginSelectAnchor = e->cursorPosition();
        m_beginSelectReset = connect(e, &Editor::textChanged, this, &MainWindow::resetBeginEndSelect);
        statusBar()->showMessage(tr("Begin/End Select: start set. Choose it again to select to the caret."), 3000);
        return;
    }
    const int anchor = m_beginSelectAnchor;
    resetBeginEndSelect();
    e->select(anchor, e->cursorPosition());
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
    if (!editor || !editor->document() || editor->document()->isUntitled()) return;
    openContainingFolder(editor->document()->filePath());
}

void MainWindow::openContainingFolder(const QString &path)
{
    const QString dir = QFileInfo(path).absolutePath();
    if (!dir.isEmpty()) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
    }
}

// Every open document, pane 1's then (after a separator) pane 2's. Choosing
// one brings it to the front of its own pane and focuses it there. The
// current document of the active pane is checked.
void MainWindow::updateWindowMenu()
{
    m_windowMenu->clear();
    TabWidget *active = activeTabWidget();
    for (TabWidget *tw : {m_tabWidget, m_tabWidget2}) {
        if (!tw || tw->count() == 0) continue;
        if (tw == m_tabWidget2 && !m_windowMenu->isEmpty()) m_windowMenu->addSeparator();
        for (int i = 0; i < tw->count(); ++i) {
            QAction *action = m_windowMenu->addAction(tw->tabText(i));
            action->setCheckable(true);
            action->setChecked(tw == active && i == tw->currentIndex());
            QPointer<QWidget> page = tw->widget(i);
            QPointer<TabWidget> pane = tw;
            connect(action, &QAction::triggered, this, [this, page, pane]() {
                if (!page || !pane || pane->indexOf(page) < 0) return;
                pane->setCurrentWidget(page);
                focusCurrentEditorIn(pane);
            });
        }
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
        LSPManager::instance().clientForDocument(lang, e->document()->filePath());
    if (!client || !client->isInitialized()) return;

    int line = e->currentLine() - 1;
    int col = e->currentColumn() - 1;
    QString uri = LSPClient::uriFromPath(e->document()->filePath());
    m_referencesSymbol = e->wordUnderCursor();  // heads the results (showReferenceResults)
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
        LSPManager::instance().clientForDocument(lang, e->document()->filePath());
    if (!client || !client->isInitialized()) return;

    int line = e->currentLine() - 1;
    int col = e->currentColumn() - 1;
    QString uri = LSPClient::uriFromPath(e->document()->filePath());
    client->rename(uri, line, col, newName);
}
