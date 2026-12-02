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
#include "incrementalsearchbar.h"

#include <QStatusBar>

#include <algorithm>

void MainWindow::ensureSearchDialog()
{
    if (m_searchDialog)
        return;
    m_searchDialog = new SearchDialog(this);
    connect(m_searchDialog, &SearchDialog::findNext, this, &MainWindow::findNext);
    connect(m_searchDialog, &SearchDialog::findPrevious, this, &MainWindow::findPrevious);
    connect(m_searchDialog, &SearchDialog::replaceOne, this, &MainWindow::replaceOneFromDialog);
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
// In selection instead and leaves the search text as it is, as Notepad++
// does. selectedText() gives line breaks as LF; CR is checked too.
void MainWindow::fillSearchFromSelection()
{
    Editor *e = currentEditor();
    if (!e || !e->hasSelection())
        return;
    const QString selected = e->selectedText();
    if (selected.contains(QLatin1Char('\n')) || selected.contains(QLatin1Char('\r')))
        m_searchDialog->setInSelection(true);
    else
        m_searchDialog->setSearchText(selected);
}

// The ranges a search covers: the selection when In selection is on, one
// range per row of a column selection as Replace All uses (nullopt, with a
// notice, when nothing is selected); otherwise the whole document.
std::optional<QVector<QPair<int, int>>> MainWindow::searchScope(Editor *e)
{
    if (!m_searchDialog->inSelection())
        return QVector<QPair<int, int>>{qMakePair(0, e->textLength())};
    const QVector<QPair<int, int>> ranges = e->selectionRanges();
    if (ranges.isEmpty()) {
        showNotification(tr("In selection is on, but nothing is selected."));
        return std::nullopt;
    }
    return ranges;
}

// Replaces every match within scope, in place, as one undo step; returns the
// count. Matches are searched in the whole text, so ^ and lookbehind at the
// edge of a selection see the text around it. Bookmarks, folds and the caret
// survive (B2).
int MainWindow::replaceAllIn(Editor *e, TransformScope scope)
{
    const QString pattern = m_searchDialog->searchText();
    const QString replacement = m_searchDialog->replaceText();
    const SearchEngine::Options options = m_searchDialog->searchOptions();
    return e->replaceMatches(scope, [&](const QString &text, int from, int to) {
        return SearchEngine().replacements(text, from, to, pattern, replacement, options);
    });
}

void MainWindow::replaceAllInCurrent()
{
    Editor *e = currentEditor();
    if (!e || !m_searchDialog || !dialogPatternIsValid() || !searchScope(e))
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
    if (!m_searchDialog || !dialogPatternIsValid())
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

// Notepad++'s Replace: the selection is replaced only when it is itself a
// match (regex replacements expanded as in Replace All), as one undo step;
// then the next match is selected.
void MainWindow::replaceOneFromDialog()
{
    Editor *e = currentEditor();
    if (!e || !m_searchDialog)
        return;
    const QString pattern = m_searchDialog->searchText();
    const SearchEngine::Options options = m_searchDialog->searchOptions();
    if (pattern.isEmpty() || !dialogPatternIsValid())
        return;
    const QPair<int, int> selection = e->selectionRange();
    SearchEngine engine;
    const std::optional<QString> with = engine.replacementAt(e->rawText(), selection.first, selection.second,
                                                             pattern, m_searchDialog->replaceText(), options);
    if (with && e->isReadOnly()) {
        notifyReadOnly(e);
        return;
    }
    if (with)
        e->replaceRange(selection.first, selection.second, *with, true);
    findWithDialog(false);
}

void MainWindow::markAllFromDialog()
{
    Editor *e = currentEditor();
    if (!e || !m_searchDialog || !dialogPatternIsValid())
        return;
    const std::optional<QVector<QPair<int, int>>> scope = searchScope(e);
    if (!scope)
        return;
    const QSet<int> lines = e->markAll(m_searchDialog->searchText(), m_searchDialog->searchOptions(), *scope);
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

// Find All in one open document, only matches inside one of ranges when any
// are given (In selection). Each result carries its Document, so activating
// it later reaches this document whatever tab is current and without opening
// anything from disk (B2). Returns the hit count.
int MainWindow::addFindAllResults(Editor *e, const QVector<QPair<int, int>> &ranges)
{
    Document *doc = e->document();
    if (!doc)
        return 0;
    const QVector<SearchResult> results = SearchEngine().findAll(
        e->toPlainText(), m_searchDialog->searchText(), m_searchDialog->searchOptions());
    const auto inScope = [&](const SearchResult &r) {
        const int start = e->positionFromLine(r.line) + r.column;
        return ranges.isEmpty() || std::any_of(ranges.cbegin(), ranges.cend(), [&](const QPair<int, int> &range) {
            return start >= range.first && start + r.length <= range.second;
        });
    };
    const QString label = doc->filePath().isEmpty() ? doc->displayName() : doc->filePath();
    int hits = 0;
    for (SearchResult r : results) {
        if (!inScope(r))
            continue;
        r.filePath = doc->filePath();
        m_searchResultsPanel->addDocumentResult(r, doc, label);
        ++hits;
    }
    return hits;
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

// Find Next / Find Previous: the dialog's text with every one of its options.
// Find Next follows the dialog's direction and Find Previous goes the other
// way. Before the dialog exists, the incremental bar's text when it is shown.
void MainWindow::findWithDialog(bool reverse)
{
    if (!m_searchDialog) {
        if (m_incrementalSearchBar && m_incrementalSearchBar->isVisible())
            incrementalFind(reverse);
        return;
    }
    Editor *e = currentEditor();
    const QString pattern = m_searchDialog->searchText();
    if (!e || pattern.isEmpty() || !dialogPatternIsValid())
        return;
    SearchEngine::Options options = m_searchDialog->searchOptions();
    options.searchBackward = options.searchBackward != reverse;
    reportFind(e->findWithOptions(pattern, options), pattern);
}

// The incremental bar: its own text, Normal mode, any case, wrapping.
void MainWindow::incrementalFind(bool backward, int from)
{
    Editor *e = currentEditor();
    const QString text = m_incrementalSearchBar->searchText();
    if (!e || text.isEmpty())
        return;
    SearchEngine::Options options;
    options.searchBackward = backward;
    reportFind(e->findWithOptions(text, options, from), text);
}

void MainWindow::reportFind(bool found, const QString &pattern)
{
    if (!found)
        statusBar()->showMessage(tr("Find: Can't find the text \"%1\"").arg(pattern), 5000);
}

// Every search action checks the dialog's pattern first: an invalid regular
// expression is named in the dialog and the status bar, and nothing is done.
bool MainWindow::dialogPatternIsValid()
{
    const QString error = SearchEngine::patternError(m_searchDialog->searchText(), m_searchDialog->searchOptions());
    m_searchDialog->setStatus(error);
    if (!error.isEmpty())
        statusBar()->showMessage(error, 5000);
    return error.isEmpty();
}
