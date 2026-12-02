#ifndef EDITOR_H
#define EDITOR_H

#include <ScintillaEdit.h>

#include <QPair>
#include <QSet>
#include <QStringList>
#include <QTextDocument>
#include <QTimer>
#include <functional>

#include "core/searchengine.h"
#include "core/lspclient.h"
#include "core/gitgutter.h"
#include "ui/completionpopup.h"
#include "ui/transformscope.h"
#include "core/texttransforms.h"

class QPrinter;
class Document;

// The modified state a synced edit leaves behind in the Document. Preserve
// restores whatever the content and draft flags were before the edit.
enum class SyncTarget { Preserve, Clean, Modified };

// A view of one Document's TextBuffer (spec 2026-11-28-scintilla-migration.md,
// 3.2): the Scintilla document belongs to the Document, and this widget only
// attaches to it with SCI_SETDOCPOINTER. The public surface is the facade of
// spec 4.2, so callers never see Scintilla or byte positions: positions and
// columns are UTF-16 code units from 0 and lines are 1-based, except
// firstVisibleLine/setFirstVisibleLine (the 0-based scroll offset) and the
// fold API, which takes 0-based line numbers as the session stores them.
class QMimeData;

class Editor : public ScintillaEdit
{
    Q_OBJECT

public:
    // Attaches only: no SyncTarget is applied (spec 3.3 D1), so a second view
    // of a modified document leaves its undo history able to reach clean.
    explicit Editor(Document *document, QWidget *parent = nullptr);
    ~Editor() override;

    Document *document() const { return m_document; }

    // Folder pane preview tab (spec 2026-12-02-folder-pane.md §3.3): set while
    // this editor's tab is the pane's preview, which the next single click in
    // the folder pane replaces. On the editor, not the tab, so it survives
    // removeTab/addTab; never saved in the session. MainWindow sets it.
    bool isPreviewTab() const { return m_previewTab; }
    void setPreviewTab(bool preview) { m_previewTab = preview; }

    // Facade (spec 4.2, editor_facade.cpp).
    int cursorPosition() const;
    void setCursorPosition(int position);
    bool hasSelection() const;
    QPair<int, int> selectionRange() const;  // [start, end), start <= end
    // Each non-empty selection's [start, end), in document order: one per row
    // of a column selection (or per caret), else just selectionRange().
    QVector<QPair<int, int>> selectionRanges() const;
    void select(int start, int end);         // anchor at start, caret at end
    int selectionLength() const;             // UTF-16 units, no allocation
    void insertText(const QString &text);    // replaces the selection
    bool isEmpty() const;
    bool isContentModified() const;
    bool canUndo() const;
    bool canRedo() const;
    void undo();
    void redo();
    bool isReadOnly() const;                 // the buffer's flag
    int lineCount() const;
    int lineLength(int line) const;          // UTF-16 units, without the EOL
    int firstVisibleLine() const;
    void setFirstVisibleLine(int line);
    int linesOnScreen() const;
    QRect caretRect() const;                 // viewport coordinates
    void ensureCaretVisible();
    int textLength() const;                  // UTF-16 units of the whole text
    int lineFromPosition(int position) const;
    int positionFromLine(int line) const;    // the line's first position
    QString wordUnderCursor() const;
    bool isLineVisible(int line) const;      // false outside 1..lineCount()
    QString lineText(int line) const;        // without the EOL; empty outside
    // Puts `with` at each position as one undo step; a surrogate pair counts
    // once. Positions ascend. The caret only shifts with the edits.
    void replaceCharacters(const QList<int> &positions, const QString &with);
    // Line numbers, a file-name header and page footers (editor_print.cpp).
    void printPages(QPrinter *printer) const;
    // Both return the buffer as it is (C1: U+00A0 and U+2028 kept).
    QString rawText() const;
    QString toPlainText() const;
    // Replaces the whole text as QPlainTextEdit::setPlainText did: one Clean
    // replace of the shared buffer, undo history emptied, caret at 0.
    void setPlainText(const QString &text);
    // QObject's and QWidget's, not ScintillaEdit's lexer-property and
    // focus-flag members of the same names, which callers never meant.
    using QWidget::setFocus;
    using QObject::setProperty;
    using QObject::property;

    void setLineNumbersVisible(bool visible);
    bool lineNumbersVisible() const { return m_lineNumbersVisible; }

    // Bookmarks: markers that move with their lines (C5). 1-based lines.
    void toggleBookmark(int line);
    void nextBookmark();
    void previousBookmark();
    void clearBookmarks();
    QSet<int> bookmarks() const;

    void setWordWrapEnabled(bool enabled);
    bool wordWrapEnabled() const;
    void setTabWidth(int width);
    int tabWidth() const { return m_tabWidth; }
    void setInsertSpaces(bool insert);
    bool insertSpaces() const { return m_insertSpaces; }

    void zoomIn(int range = 1);
    void zoomOut(int range = 1);
    void resetZoom();

    void goToLine(int line);
    int currentLine() const;
    int currentColumn() const;   // logical (not visual) column under wrap, + 1

    bool findNext(const QString &text, QTextDocument::FindFlags flags = QTextDocument::FindFlags());
    bool findPrevious(const QString &text, QTextDocument::FindFlags flags = QTextDocument::FindFlags());
    // Find Next with every Find-dialog option, backward when opts.searchBackward.
    // from < 0: from the selection end (its start when backward); otherwise
    // from that UTF-16 position. False, with the selection unchanged, when
    // nothing matches.
    bool findWithOptions(const QString &pattern, const SearchEngine::Options &opts, int from = -1);
    int replaceAll(const QString &findText, const QString &replaceText,
                   QTextDocument::FindFlags flags = QTextDocument::FindFlags());

    // Marks matches that lie within [from, to); to < 0 means the end.
    // Returns the 1-based lines that got a mark (Mark's "Bookmark line").
    QSet<int> markAll(const QString &pattern, const SearchEngine::Options &opts, int from = 0, int to = -1);
    // The same, for matches that lie within one of ranges (each [from, to),
    // sorted and not overlapping, as selectionRanges() gives them).
    QSet<int> markAll(const QString &pattern, const SearchEngine::Options &opts,
                      const QVector<QPair<int, int>> &ranges);
    // Whether [start, end) lies within one of ranges (sorted, not
    // overlapping): a binary search, so a match costs O(log rows).
    static bool rangesContain(const QVector<QPair<int, int>> &ranges, int start, int end);
    void clearMarks();
    int markCount() const { return m_markCount; }

    QString selectedText() const;   // line breaks as LF (C2)
    void replaceSelection(const QString &text);

    bool isColumnSelectionActive() const;
    void clearColumnSelection();

    void setLanguage(const QString &language);
    QString language() const;

    void setDiagnostics(const QVector<Diagnostic> &diagnostics);
    void showLSPCompletions(const QVector<CompletionItem> &items);
    void requestHover(int line, int character);
    void requestGotoDefinition();
    void requestLSPCompletion();

    // Sync (spec 3.2): one buffer, so there is nothing to copy.
    void syncToDocument();
    void syncFromDocument();   // re-attaches if the buffer was replaced
    void runSyncedEdit(SyncTarget target, const std::function<void()> &edit);

    // Text transforms (editor_transforms.cpp). textInRange and replaceRange
    // are the only replacement point; positions are UTF-16, text uses LF.
    bool applyTextTransform(TransformScope scope, const TextTransform &fn);
    QString textInRange(int start, int end) const;
    // Whether the text that scope covers runs to the end of the document.
    bool scopeEndsDocument(TransformScope scope) const;
    void replaceRange(int start, int end, const QString &text, bool selectResult);
    // Replace All: find gets the whole text and the scope [from, to) and
    // returns the matches inside it (UTF-16 offsets into the whole text);
    // each is replaced in place as one undo action. Returns the match count.
    using MatchFinder = std::function<QVector<SearchEngine::Replacement>(const QString &, int, int)>;
    int replaceMatches(TransformScope scope, const MatchFinder &find);
    // The listed lines (0-based; a trailing EOL starts no line, as in
    // TextTransforms::splitLines) are deleted in place as one undo action, so
    // the other lines keep their bookmarks, through Undo too (B2).
    bool removeLines(const QSet<int> &lines);
    void insertBlankLine(bool above);
    void setBookmarks(const QSet<int> &lines);  // 1-based line numbers
    QString selectWordIfNoSelection();
    bool selectBetweenMatchingBraces();
    void goToLineColumn(int line, int column);
    void goToPosition(int position);  // 0-based
    TextTransforms::CommentSyntax commentSyntax() const;

    void duplicateLine();
    void deleteLine();
    void moveLineUp();
    void moveLineDown();
    void toggleComment();
    void sortLinesAscending();
    void sortLinesDescending();
    void removeDuplicateLines();
    void trimTrailingWhitespace();
    void joinLines();
    void toUpperCase();
    void toLowerCase();
    void toTitleCase();

    // Folding is view-only (D2). Lines here are 0-based.
    void setFoldingEnabled(bool enabled);
    bool foldingEnabled() const { return m_foldingEnabled; }
    void foldAll();
    void unfoldAll();
    void toggleFoldAtCursor();
    void foldAt(int line);
    void unfoldAt(int line);
    void toggleFoldAt(int line);
    // The fold header for a Current Level command: line itself when it is a
    // header, else the header of the block enclosing it (Notepad++); -1: none.
    int foldHeaderFor(int line) const;
    bool isFoldableLine(int line) const;
    bool isFoldedLine(int line) const;
    QList<int> foldedRegions() const;  // folded header lines, derived on demand

    void setShowWhitespace(bool show);
    bool showWhitespace() const { return m_showWhitespace; }
    void setShowEOL(bool show);
    bool showEOL() const { return m_showEOL; }
    void setShowIndentGuide(bool show);
    bool showIndentGuide() const { return m_showIndentGuide; }

    // Column editing over the rectangular (or multiple) selection.
    void insertTextAtColumn(const QString &text);
    void insertNumbersAtColumn(int initial, int increment, bool leadingZeros);
    void deleteColumnSelection();
    void pasteAtColumn();

    void addCursorAtPosition(int position);
    void selectNextOccurrence();
    void selectAllOccurrences();
    bool hasMultipleCursors() const;

    // Every paste goes through these, never ScintillaEdit's: Scintilla's Qt
    // paste dereferences QClipboard::mimeData() unchecked, and it is null when
    // nothing is on the clipboard (sweep B13). editor_events.cpp.
    bool canPaste() const;
    void paste();
    // Whether a middle click may paste PRIMARY: only where the platform has
    // one and it holds data (Scintilla reads it unchecked too).
    static bool selectionPasteAllowed(bool supportsSelection, const QMimeData *selection);

    void setAutoCloseBrackets(bool enabled) { m_autoCloseBrackets = enabled; }
    bool autoCloseBrackets() const { return m_autoCloseBrackets; }

signals:
    void textChanged();
    void cursorPositionChanged();
    void selectionChanged();
    void undoAvailable(bool available);
    void redoAvailable(bool available);

public slots:
    void jumpToMatchingBracket();

protected:
    void keyPressEvent(QKeyEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    // editor.cpp: attach, set-up, notifications, state signals
    void attachBuffer();
    void applyDocumentSettings();
    void setupView();
    void setupKeyBindings();
    void setupTimers();
    void connectSignals();
    void applySettings();
    void applyLook();
    void applyLanguage();
    void onNotify(Scintilla::NotificationData *scn);
    void onModified(const Scintilla::NotificationData *scn);
    void onUpdateUi();
    void onCharAdded(int ch);
    void notifyCaret();
    void notifyUndoState();
    QString indentString() const;
    void updateEolRepresentation();

    // editor_facade.cpp: UTF-16 <-> byte positions and buffer reads
    sptr_t bytePos(int utf16) const;
    int utf16Pos(sptr_t pos) const;
    QByteArray bytesInRange(sptr_t start, sptr_t end) const;
    sptr_t caretPos() const;
    void setSelectionBytes(sptr_t anchor, sptr_t caret);
    void revealRange(sptr_t start, sptr_t end);
    void ensureStyledTo(sptr_t pos) const;

    // editor_margins.cpp
    void setupMargins();
    void setupMarkers();
    void updateMarginWidths();
    void updateGitGutter();
    void applyGitMarkers();
    void onMarginClick(sptr_t position, int margin);
    void parkCaretOutside(int header, int lastLine);
    int lastFoldLine(int header) const;

    // editor_search.cpp
    void setFindFlags(QTextDocument::FindFlags flags);
    bool searchTarget(const QByteArray &needle, sptr_t from, sptr_t to);
    void selectFound();
    bool findLiteral(const QString &text, const SearchEngine::Options &opts, int from);
    bool findRegex(const QString &pattern, const SearchEngine::Options &opts, int from);
    void revealSelections();
    void updateBraceMatch();
    void showDiagnosticTip(int x, int y);
    void keepMainSelection();

    // editor_events.cpp
    bool handleCompletionKey(QKeyEvent *event);
    bool handleShortcut(QKeyEvent *event);
    bool handleAutoClose(const QString &typed);
    bool handlePairBackspace();
    void autoIndentNewLines();
    bool isInsideString(int line, int column) const;
    void addCaretAt(const QPoint &point);

    // editor_lineops.cpp
    void transformLines(const std::function<QString(const QString &)> &fn);
    QVector<QPair<sptr_t, sptr_t>> selectionSpans() const;  // (start, virtual space)
    void insertAtSpans(const QStringList &texts);
    void deleteLineRun(int first, int last, int lines, bool trailingEol);
    void restoreBookmarkSnapshot(int token, bool undone);

    // editor_completion.cpp
    void triggerCompletion();
    QString wordBeforeCaret(int *start) const;
    QVector<SimpleCompletionItem> gatherCompletions(const QString &prefix);
    QVector<SimpleCompletionItem> gatherPathCompletions(const QString &prefix);
    QVector<SimpleCompletionItem> gatherWordCompletions(const QString &prefix, QSet<QString> &seen);
    static int fuzzyMatchScore(const QString &candidate, const QString &pattern);
    QVector<SimpleCompletionItem> getSnippetsForLanguage(const QString &language);
    bool tryExpandSnippet();
    void ensureCompletionPopup();
    void insertCompletion(const QString &completion);
    void showPopupAtCaret();

    // editor_transforms.cpp
    QPair<int, int> scopeRange(TransformScope scope) const;
    QVector<SearchEngine::Replacement> matchesInSelections(const QString &text, const MatchFinder &find) const;
    QVector<QPair<sptr_t, sptr_t>> byteSpans(const QString &text,
                                             const QVector<SearchEngine::Replacement> &matches) const;
    void applyReplacements(const QString &text, const QVector<SearchEngine::Replacement> &matches,
                           const QVector<QPair<sptr_t, sptr_t>> &spans);

    Document *m_document;
    void *m_attachedDoc = nullptr;  // the Scintilla document this view shows

    bool m_lineNumbersVisible = true;
    bool m_foldingEnabled = true;
    int m_tabWidth = 4;
    bool m_insertSpaces = true;
    int m_zoomLevel = 0;
    int m_markCount = 0;
    bool m_batchEdit = false;  // replaceMatches: one textChanged for the batch
    bool m_showWhitespace = false;
    bool m_showEOL = false;
    bool m_showIndentGuide = false;
    bool m_autoCloseBrackets = true;
    bool m_previewTab = false;
    QStringList m_diagnosticMessages;  // indicator value - 1 -> message

    // Last state the signals reported, so each fires only on a change.
    sptr_t m_lastCaret = -1;
    sptr_t m_lastAnchor = -1;
    bool m_lastCanUndo = false;
    bool m_lastCanRedo = false;

    // Alt+click adds a caret only when the mouse did not drag.
    bool m_altClickPending = false;
    QPoint m_altClickPos;
    QVector<QPair<sptr_t, sptr_t>> m_selectionsBeforeAlt;

    QTimer *m_completionTimer = nullptr;
    CompletionPopup *m_completionPopup = nullptr;
    GitGutter *m_gitGutter = nullptr;
    QTimer *m_gitGutterTimer = nullptr;
};

#endif // EDITOR_H
