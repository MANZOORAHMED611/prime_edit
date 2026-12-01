// The Find dialog's wiring, with the Notepad++ "In selection" option for
// Replace All, Count and Mark, and Replace All in All Opened Documents.
// Replacements change the in-memory buffers only: a document becomes
// modified and is never saved here.
#include "mainwindow.h"
#include "editor.h"
#include "searchdialog.h"
#include "searchresultspanel.h"
#include "tabwidget.h"
#include "core/document.h"
#include "core/searchengine.h"

#include <QStatusBar>

void MainWindow::ensureSearchDialog()
{
    if (m_searchDialog)
        return;
    m_searchDialog = new SearchDialog(this);
    connect(m_searchDialog, &SearchDialog::findNext, this, &MainWindow::findNext);
    connect(m_searchDialog, &SearchDialog::findPrevious, this, &MainWindow::findPrevious);
    connect(m_searchDialog, &SearchDialog::replaceOne, this, [this]() {
        Editor *e = currentEditor();
        if (!e || !m_searchDialog) return;
        if (!e->selectedText().isEmpty()) {
            e->insertText(m_searchDialog->replaceText());
        }
        findNext();
    });
    connect(m_searchDialog, &SearchDialog::replaceAll, this, &MainWindow::replaceAllInCurrent);
    connect(m_searchDialog, &SearchDialog::replaceAllInAllOpen, this, &MainWindow::replaceAllInAllOpen);
    connect(m_searchDialog, &SearchDialog::countRequested, this, &MainWindow::onCountRequested);
    connect(m_searchDialog, &SearchDialog::findAllInCurrent, this, &MainWindow::onFindAllInCurrent);
    connect(m_searchDialog, &SearchDialog::findAllInAllOpen, this, &MainWindow::onFindAllInAllOpen);
    connect(m_searchDialog, &SearchDialog::findInFiles, this, &MainWindow::onFindInFiles);
    connect(m_searchDialog, &SearchDialog::markAll, this, &MainWindow::markAllFromDialog);
    connect(m_searchDialog, &SearchDialog::clearMarks, this, [this]() {
        Editor *e = currentEditor();
        if (e) e->clearMarks();
    });
}

// A one-line selection becomes the search text. A multi-line one turns on
// In selection instead, as Notepad++ does.
void MainWindow::fillSearchFromSelection()
{
    Editor *e = currentEditor();
    if (!e || !e->hasSelection())
        return;
    const QString selected = e->selectedText();
    if (selected.contains(QChar::ParagraphSeparator))
        m_searchDialog->setInSelection(true);
    else
        m_searchDialog->setSearchText(selected);
}

// The text a search covers: the selection when In selection is on (nullopt,
// with a notice, when nothing is selected), otherwise the whole document.
std::optional<QString> MainWindow::searchScopeText(Editor *e)
{
    if (!m_searchDialog->inSelection())
        return e->rawText();
    if (!e->hasSelection()) {
        showNotification(tr("In selection is on, but nothing is selected."));
        return std::nullopt;
    }
    const QPair<int, int> selection = e->selectionRange();
    return e->textInRange(selection.first, selection.second);
}

// Replaces every match within scope, in place, as one undo step; returns the
// count. Bookmarks, folds and the caret survive (B2).
int MainWindow::replaceAllIn(Editor *e, TransformScope scope)
{
    const QString pattern = m_searchDialog->searchText();
    const QString replacement = m_searchDialog->replaceText();
    const SearchEngine::Options options = m_searchDialog->searchOptions();
    return e->replaceMatches(scope, [&](const QString &text) {
        return SearchEngine().replacements(text, pattern, replacement, options);
    });
}

void MainWindow::replaceAllInCurrent()
{
    Editor *e = currentEditor();
    if (!e || !m_searchDialog || !searchScopeText(e))
        return;
    if (e->isReadOnly()) {
        notifyReadOnly(e);
        return;
    }
    const int count = replaceAllIn(e, m_searchDialog->inSelection() ? TransformScope::Selection
                                                                    : TransformScope::Document);
    statusBar()->showMessage(tr("Replace All: %n occurrence(s) replaced", nullptr, count), 5000);
}

// Every open document once (a document can be shown in both panes);
// read-only ones are skipped and counted.
void MainWindow::replaceAllInAllOpen()
{
    if (!m_searchDialog)
        return;
    QSet<Document *> seen;
    int total = 0, documents = 0, readOnly = 0;
    for (Editor *e : allEditors()) {
        if (seen.contains(e->document()))
            continue;
        seen.insert(e->document());
        if (e->isReadOnly()) {
            ++readOnly;
            continue;
        }
        const int count = replaceAllIn(e, TransformScope::Document);
        total += count;
        documents += count ? 1 : 0;
    }
    statusBar()->showMessage(tr("Replace All in All Opened Documents: %1 occurrence(s) in %2 document(s)")
                                 .arg(total).arg(documents), 5000);
    if (readOnly)
        showNotification(tr("%n read-only document(s) were not changed.", nullptr, readOnly));
}

void MainWindow::markAllFromDialog()
{
    Editor *e = currentEditor();
    if (!e || !m_searchDialog || !searchScopeText(e))
        return;
    const QPair<int, int> selection = e->selectionRange();
    const bool inSelection = m_searchDialog->inSelection();
    const QSet<int> lines = e->markAll(m_searchDialog->searchText(), m_searchDialog->searchOptions(),
                                       inSelection ? selection.first : 0,
                                       inSelection ? selection.second : -1);
    // Notepad++ "Bookmark line": each line with a match is bookmarked too;
    // bookmarks already set stay.
    if (m_searchDialog->bookmarkLine() && !lines.isEmpty())
        e->setBookmarks(e->bookmarks() | lines);
}

// Find in Files results open their file; Find All results (open documents)
// go to their Document.
void MainWindow::connectSearchResults()
{
    connect(m_searchResultsPanel, &SearchResultsPanel::resultActivated,
            this, &MainWindow::onSearchResultActivated);
    connect(m_searchResultsPanel, &SearchResultsPanel::documentResultActivated,
            this, &MainWindow::onDocumentResultActivated);
}

// Find All in one open document. Each result carries its Document, so
// activating it later reaches this document whatever tab is current and
// without opening anything from disk (B2). Returns the hit count.
int MainWindow::addFindAllResults(Editor *e)
{
    Document *doc = e->document();
    if (!doc)
        return 0;
    const QVector<SearchResult> results = SearchEngine().findAll(
        e->toPlainText(), m_searchDialog->searchText(), m_searchDialog->searchOptions());
    const QString label = doc->filePath().isEmpty() ? doc->displayName() : doc->filePath();
    for (SearchResult r : results) {
        r.filePath = doc->filePath();
        m_searchResultsPanel->addDocumentResult(r, doc, label);
    }
    return int(results.size());
}

// The editor showing document, brought to the front in its pane: the current
// editor when it shows it, else the active pane's, else the other pane's.
Editor *MainWindow::activateDocumentEditor(Document *document)
{
    Editor *current = currentEditor();
    if (current && current->document() == document)
        return current;
    for (TabWidget *tw : {activeTabWidget(), inactiveTabWidget()}) {
        for (int i = 0; tw && i < tw->count(); ++i) {
            Editor *ed = qobject_cast<Editor *>(tw->widget(i));
            if (ed && ed->document() == document) {
                tw->setCurrentIndex(i);
                focusCurrentEditorIn(tw);
                return ed;
            }
        }
    }
    return nullptr;
}

// A Find All result: its document if still open; if it was closed, its file
// is opened again (an untitled one is gone, so nothing happens).
void MainWindow::onDocumentResultActivated(Document *document, const QString &filePath, int line)
{
    Editor *e = document ? activateDocumentEditor(document) : nullptr;
    if (!e && !document && !filePath.isEmpty())
        e = openFile(filePath);
    if (e)
        e->goToLine(line);
}
