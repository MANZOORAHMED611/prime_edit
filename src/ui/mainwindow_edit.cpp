// Edit, line, case and search commands on the current editor, printing,
// and the View toggles and zoom.
#include "mainwindow.h"
#include "tabwidget.h"
#include "editor.h"
#include "searchdialog.h"
#include "searchresultspanel.h"
#include "incrementalsearchbar.h"
#include "core/searchengine.h"
#include "utils/settings.h"

#include <QDockWidget>
#include <QInputDialog>
#include <QMessageBox>
#include <QPrintPreviewDialog>
#include <QPrinter>
#include <QSet>
#include <climits>

void MainWindow::undo()
{
    Editor *editor = currentEditor();
    if (editor) {
        editor->undo();
    }
}

void MainWindow::redo()
{
    Editor *editor = currentEditor();
    if (editor) {
        editor->redo();
    }
}

void MainWindow::cut()
{
    Editor *editor = currentEditor();
    if (editor) {
        editor->cut();
    }
}

void MainWindow::copy()
{
    Editor *editor = currentEditor();
    if (editor) {
        editor->copy();
    }
}

void MainWindow::paste()
{
    Editor *editor = currentEditor();
    if (editor) {
        editor->paste();
    }
}

void MainWindow::selectAll()
{
    Editor *editor = currentEditor();
    if (editor) {
        editor->selectAll();
    }
}

void MainWindow::printFile()
{
    Editor *editor = currentEditor();
    if (!editor) return;
    // The preview lays out the whole text: minutes for a LargeFile view (B2).
    if (isLargeFileView(editor)) {
        showNotification(largeFileRefusal(tr("Print")));
        return;
    }

    QPrinter printer(QPrinter::HighResolution);
    QPrintPreviewDialog preview(&printer, this);
    connect(&preview, &QPrintPreviewDialog::paintRequested, this, [this, editor](QPrinter *p) {
        printDocument(p, editor);
    });
    preview.exec();
}

void MainWindow::printDocument(QPrinter *printer, Editor *editor)
{
    if (!printer || !editor) return;
    editor->printPages(printer);
}

void MainWindow::duplicateLine()
{
    Editor *editor = writableEditor();
    if (editor) {
        editor->duplicateLine();
    }
}

void MainWindow::deleteLine()
{
    Editor *editor = writableEditor();
    if (editor) {
        editor->deleteLine();
    }
}

void MainWindow::moveLineUp()
{
    Editor *editor = writableEditor();
    if (editor) {
        editor->moveLineUp();
    }
}

void MainWindow::moveLineDown()
{
    Editor *editor = writableEditor();
    if (editor) {
        editor->moveLineDown();
    }
}

void MainWindow::toggleComment()
{
    Editor *editor = writableEditor();
    if (editor) {
        editor->toggleComment();
    }
}

void MainWindow::removeDuplicateLines()
{
    Editor *editor = writableEditor();
    if (editor) {
        editor->removeDuplicateLines();
    }
}

void MainWindow::joinLines()
{
    Editor *editor = writableEditor();
    if (editor) {
        editor->joinLines();
    }
}

void MainWindow::toUpperCase()
{
    Editor *editor = writableEditor();
    if (editor) {
        editor->toUpperCase();
    }
}

void MainWindow::toLowerCase()
{
    Editor *editor = writableEditor();
    if (editor) {
        editor->toLowerCase();
    }
}

void MainWindow::find()
{
    ensureSearchDialog();
    fillSearchFromSelection();
    m_searchDialog->showTab(0);
    m_searchDialog->show();
    m_searchDialog->raise();
    m_searchDialog->activateWindow();
}

void MainWindow::findNext()
{
    findWithDialog(false);
}

void MainWindow::findPrevious()
{
    findWithDialog(true);
}

void MainWindow::replace()
{
    ensureSearchDialog();
    fillSearchFromSelection();
    m_searchDialog->showTab(1);
    m_searchDialog->show();
    m_searchDialog->raise();
    m_searchDialog->activateWindow();
}

void MainWindow::showIncrementalSearch()
{
    m_incrementalSearchBar->activate();
}

void MainWindow::onSearchResultActivated(const QString &filePath, int line)
{
    if (!filePath.isEmpty()) {
        openFile(filePath);
    }
    Editor *e = currentEditor();
    if (e) {
        e->goToLine(line);
    }
}

void MainWindow::onFindAllInCurrent()
{
    Editor *e = currentEditor();
    if (!e || !m_searchDialog || !dialogPatternIsValid()) return;
    const std::optional<QVector<QPair<int, int>>> scope = searchScope(e);  // whole text, or "In selection"
    if (!scope) return;

    m_searchResultsPanel->clear();
    // Each result names its Document (B2). The whole text needs no filter.
    const int hits = addFindAllResults(e, m_searchDialog->inSelection() ? *scope : QVector<QPair<int, int>>());
    m_searchResultsPanel->setHeader(m_searchDialog->searchText(), hits, 1);
    m_searchResultsDock->show();
}

void MainWindow::onFindAllInAllOpen()
{
    if (!m_searchDialog || !dialogPatternIsValid()) return;

    m_searchResultsPanel->clear();

    int totalHits = 0;
    int totalFiles = 0;

    // Both panes, each document once (it can be shown in both).
    QSet<Document *> seen;
    for (Editor *e : allEditors()) {
        if (!e->document() || seen.contains(e->document()))
            continue;
        seen.insert(e->document());
        const int hits = addFindAllResults(e);
        totalHits += hits;
        totalFiles += hits ? 1 : 0;
    }

    m_searchResultsPanel->setHeader(m_searchDialog->searchText(),
                                     totalHits, totalFiles);
    m_searchResultsDock->show();
}

void MainWindow::onFindInFiles()
{
    if (!m_searchDialog || !dialogPatternIsValid()) return;

    SearchEngine *engine = new SearchEngine(this);

    m_searchResultsPanel->clear();
    m_searchResultsDock->show();

    connect(engine, &SearchEngine::fileSearchResult, this, [this](const SearchResult &result) {
        m_searchResultsPanel->addResult(result);
    });

    connect(engine, &SearchEngine::fileSearchFinished, this,
            [this, engine](int totalHits, int totalFiles) {
        m_searchResultsPanel->setHeader(m_searchDialog ? m_searchDialog->searchText() : QString(),
                                         totalHits, totalFiles);
        engine->deleteLater();
    });

    engine->findInFiles({m_searchDialog->directory(),
                         m_searchDialog->searchText(),
                         m_searchDialog->fileFilter(),
                         m_searchDialog->searchOptions(),
                         m_searchDialog->recursive(),
                         m_searchDialog->includeHidden()});
}

void MainWindow::onCountRequested()
{
    Editor *e = currentEditor();
    if (!e || !m_searchDialog || !dialogPatternIsValid()) return;
    const std::optional<QVector<QPair<int, int>>> scope = searchScope(e);  // whole text, or "In selection"
    if (!scope) return;

    SearchEngine engine;
    const QString text = e->rawText();
    int count = 0;
    for (const QPair<int, int> &range : *scope)  // each row of a column selection
        count += engine.matchCountIn(text, range.first, range.second,
                                     m_searchDialog->searchText(), m_searchDialog->searchOptions());
    QMessageBox::information(this, tr("Count"),
                             tr("%1 matches found").arg(count));
}

// Typing searches from the selection start, so the match under the caret
// grows ("a" then "ab") instead of being skipped.
void MainWindow::onIncrementalSearchChanged(const QString &text)
{
    Editor *e = currentEditor();
    if (!e || text.isEmpty()) return;
    incrementalFind(false, e->selectionRange().first);
}

void MainWindow::goToLineDialog()
{
    Editor *editor = currentEditor();
    if (!editor) {
        return;
    }

    bool ok;
    int line = QInputDialog::getInt(this, tr("Go to Line"), tr("Line number:"),
                                    1, 1, INT_MAX, 1, &ok);
    if (ok) {
        goToLine(line);
    }
}

void MainWindow::toggleWordWrap()
{
    bool wrap = !Settings::instance().wordWrap();
    Settings::instance().setWordWrap(wrap);

    for (int i = 0; i < m_tabWidget->count(); ++i) {
        Editor *editor = qobject_cast<Editor*>(m_tabWidget->widget(i));
        if (editor) {
            editor->setWordWrapEnabled(wrap);
        }
    }
}

void MainWindow::toggleLineNumbers()
{
    bool show = !Settings::instance().showLineNumbers();
    Settings::instance().setShowLineNumbers(show);

    for (int i = 0; i < m_tabWidget->count(); ++i) {
        Editor *editor = qobject_cast<Editor*>(m_tabWidget->widget(i));
        if (editor) {
            editor->setLineNumbersVisible(show);
        }
    }
}

void MainWindow::toggleTerminal()
{
    if (m_terminalDock) {
        m_terminalDock->setVisible(!m_terminalDock->isVisible());
    }
}

void MainWindow::zoomIn()
{
    Editor *editor = currentEditor();
    if (editor) {
        editor->zoomIn();
    }
}

void MainWindow::zoomOut()
{
    Editor *editor = currentEditor();
    if (editor) {
        editor->zoomOut();
    }
}

void MainWindow::resetZoom()
{
    Editor *editor = currentEditor();
    if (editor) {
        editor->resetZoom();
    }
}
