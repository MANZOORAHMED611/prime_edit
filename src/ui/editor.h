#ifndef EDITOR_H
#define EDITOR_H

#include <QPlainTextEdit>
#include <QTextDocument>
#include <QMap>
#include <QSet>
#include <QTimer>
#include <functional>

#include "core/searchengine.h"
#include "core/lspclient.h"
#include "core/gitgutter.h"
#include "ui/completionpopup.h"
#include "ui/transformscope.h"
#include "core/texttransforms.h"

class QPainter;
class QPrinter;
struct Theme;
class Document;
class SyntaxHighlighter;
class LineNumberArea;

// The modified state a synced edit leaves behind in both the QTextDocument and
// the Document. Preserve restores whatever both flags were before the edit.
enum class SyncTarget { Preserve, Clean, Modified };

class Editor : public QPlainTextEdit
{
    Q_OBJECT

public:
    static constexpr int BOOKMARK_MARGIN_WIDTH = 16;
    static constexpr int FOLD_MARGIN_WIDTH = 16;
    static constexpr int GIT_GUTTER_WIDTH = 3;

    explicit Editor(Document *document, QWidget *parent = nullptr);
    ~Editor() override;

    Document *document() const { return m_document; }

    // Facade (spec §4.2, editor_facade.cpp). Callers outside the editor use
    // these instead of QTextCursor/QTextDocument, so the Scintilla port only
    // rewrites their bodies. Positions are UTF-16 code units from 0; lines
    // are 1-based, except firstVisibleLine/setFirstVisibleLine, which are the
    // 0-based scroll offset (today's vertical scroll bar value, and the value
    // Session stores as scrollPosition).
    int cursorPosition() const;
    void setCursorPosition(int position);
    bool hasSelection() const;
    QPair<int, int> selectionRange() const;  // [start, end), start <= end
    void select(int start, int end);         // anchor at start, caret at end
    int selectionLength() const;             // UTF-16 units (status bar)
    void insertText(const QString &text);    // replaces the selection
    bool isEmpty() const;
    bool isContentModified() const;
    bool canUndo() const;
    bool canRedo() const;
    int lineCount() const;
    int lineLength(int line) const;          // UTF-16 units, without the EOL
    int firstVisibleLine() const;
    void setFirstVisibleLine(int line);
    int linesOnScreen() const;
    QRect caretRect() const;
    void ensureCaretVisible();
    // Beyond the §4.2 table: members the UI callers need that it lacks.
    int textLength() const;                  // UTF-16 units, without a final EOL
    int lineFromPosition(int position) const;
    int positionFromLine(int line) const;    // the line's first position
    QString wordUnderCursor() const;
    // Amendment A5 (spec §5.4): fold-visibility reads for the A4 test ports.
    // An out-of-range line is not visible and has no text.
    bool isLineVisible(int line) const;
    QString lineText(int line) const;        // without the EOL
    // Puts `with` at each position as one undo step; a surrogate pair counts
    // once. Positions ascend. The caret only shifts with the edits.
    void replaceCharacters(const QList<int> &positions, const QString &with);
    // Prints with line numbers, a file-name header and page footers
    // (editor_print.cpp).
    void printPages(QPrinter *printer) const;

    // Line numbers
    int lineNumberAreaWidth() const;
    void lineNumberAreaPaintEvent(QPaintEvent *event);
    // A click in the gutter; false when it is below the last line.
    bool lineNumberAreaMousePress(const QPoint &pos);
    void setLineNumbersVisible(bool visible);
    bool lineNumbersVisible() const { return m_lineNumbersVisible; }

    // Bookmarks
    void toggleBookmark(int line);
    void nextBookmark();
    void previousBookmark();
    void clearBookmarks();
    QSet<int> bookmarks() const { return m_bookmarks; }

    // Gutter section widths
    int bookmarkMarginWidth() const;
    int foldMarginWidth() const;

    // Expose protected QPlainTextEdit methods for LineNumberArea
    using QPlainTextEdit::firstVisibleBlock;
    using QPlainTextEdit::blockBoundingGeometry;
    using QPlainTextEdit::blockBoundingRect;
    using QPlainTextEdit::contentOffset;

    // Settings
    void setWordWrapEnabled(bool enabled);
    bool wordWrapEnabled() const;
    void setTabWidth(int width);
    int tabWidth() const { return m_tabWidth; }
    void setInsertSpaces(bool insert);
    bool insertSpaces() const { return m_insertSpaces; }

    // Zoom
    void zoomIn(int range = 1);
    void zoomOut(int range = 1);
    void resetZoom();

    // Navigation
    void goToLine(int line);
    int currentLine() const;
    int currentColumn() const;

    // Search
    bool findNext(const QString &text, QTextDocument::FindFlags flags = QTextDocument::FindFlags());
    bool findPrevious(const QString &text, QTextDocument::FindFlags flags = QTextDocument::FindFlags());
    int replaceAll(const QString &findText, const QString &replaceText,
                   QTextDocument::FindFlags flags = QTextDocument::FindFlags());

    // Mark system
    // Marks matches that lie within [from, to); to < 0 means the end.
    void markAll(const QString &pattern, const SearchEngine::Options &opts, int from = 0, int to = -1);
    void clearMarks();
    int markCount() const { return m_markSelections.size(); }

    // Selection
    QString selectedText() const;
    void replaceSelection(const QString &text);

    // Column/block selection
    bool isColumnSelectionActive() const { return m_columnSelection.active; }
    void clearColumnSelection();

    // Language
    void setLanguage(const QString &language);
    QString language() const;

    // LSP integration
    void setDiagnostics(const QVector<Diagnostic> &diagnostics);
    void showLSPCompletions(const QVector<CompletionItem> &items);
    void requestHover(int line, int character);
    void requestGotoDefinition();
    void requestLSPCompletion();

    // Sync
    void syncToDocument();
    void syncFromDocument();
    void runSyncedEdit(SyncTarget target, const std::function<void()> &edit);
    QString rawText() const;

    // Text transforms (editor_transforms.cpp). applyTextTransform runs fn on
    // the scoped text and writes the result back as one undo step; it returns
    // false when the scope is empty, nothing changed, or the file is read-only.
    bool applyTextTransform(TransformScope scope, const TextTransform &fn);
    // The adapter every transform goes through. Positions are QTextDocument
    // positions; text uses LF for line breaks. The Scintilla port rewrites
    // only these two.
    QString textInRange(int start, int end) const;
    void replaceRange(int start, int end, const QString &text, bool selectResult);
    void insertBlankLine(bool above);
    void setBookmarks(const QSet<int> &lines);  // 1-based line numbers
    QString selectWordIfNoSelection();
    bool selectBetweenMatchingBraces();
    void goToLineColumn(int line, int column);
    void goToPosition(int position);  // 0-based
    // The current language's comment delimiters (empty for plain text).
    TextTransforms::CommentSyntax commentSyntax() const;

    // Line operations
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

    // Code folding
    void setFoldingEnabled(bool enabled);
    bool foldingEnabled() const { return m_foldingEnabled; }
    void foldAll();
    void unfoldAll();
    void toggleFoldAtCursor();
    void foldAt(int blockNumber);
    void unfoldAt(int blockNumber);
    void toggleFoldAt(int blockNumber);
    bool isFoldableLine(int blockNumber) const;
    bool isFoldedLine(int blockNumber) const;
    // Header block numbers of the folded regions, the form the session stores.
    // Computed on demand from the blocks (spec D2); nothing is cached.
    QList<int> foldedRegions() const;

    // Whitespace / EOL / indent guide visualization
    void setShowWhitespace(bool show);
    bool showWhitespace() const { return m_showWhitespace; }
    void setShowEOL(bool show);
    bool showEOL() const { return m_showEOL; }
    void setShowIndentGuide(bool show);
    bool showIndentGuide() const { return m_showIndentGuide; }

    // Column editing
    void insertTextAtColumn(const QString &text);
    void insertNumbersAtColumn(int initial, int increment, bool leadingZeros);
    void deleteColumnSelection();
    void pasteAtColumn();

    // Multi-cursor editing
    void addCursorAtPosition(int position);
    void selectNextOccurrence();
    void selectAllOccurrences();
    bool hasMultipleCursors() const { return !m_extraCursors.isEmpty(); }

    // Auto-close brackets
    void setAutoCloseBrackets(bool enabled);
    bool autoCloseBrackets() const { return m_autoCloseBrackets; }

    // Rainbow brackets
    void setRainbowBrackets(bool enabled);
    bool rainbowBrackets() const { return m_rainbowBrackets; }

public slots:
    void jumpToMatchingBracket();

protected:
    bool event(QEvent *e) override;
    void resizeEvent(QResizeEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private slots:
    void updateLineNumberAreaWidth(int newBlockCount);
    void updateLineNumberArea(const QRect &rect, int dy);
    void highlightCurrentLine();
    void onTextChanged();

private:
    void setupEditor();
    void loadInitialContent();
    void bindReadOnly();
    void applyReadOnly(bool readOnly);
    void applySettings();
    QString indentString() const;
    // [start, end) a TransformScope covers; start == end when it is empty.
    QPair<int, int> scopeRange(TransformScope scope) const;

    Document *m_document;
    SyntaxHighlighter *m_highlighter;
    LineNumberArea *m_lineNumberArea;

    QSet<int> m_bookmarks;
    bool m_bookmarkMarginVisible = true;
    bool m_foldMarginVisible = true;

    int m_tabWidth = 4;
    bool m_insertSpaces = true;
    bool m_lineNumbersVisible = true;
    bool m_foldingEnabled = true;
    int m_zoomLevel = 0;
    int m_baseFontSize;

    bool m_syncing = false;

    // Code folding (view-only: hidden blocks plus a header marker, spec D2)
    int findFoldEnd(int blockNumber) const;
    void setupFoldTracking();
    void revealBlock(const QTextBlock &block);
    void revealRange(const QTextCursor &range);
    void revealEditedFolds(int position, int removed, int added);
    void refreshFoldLayout(int from, int length);

    // Column/block selection
    struct ColumnSelection {
        int startLine = -1, startCol = -1;
        int endLine = -1, endCol = -1;
        bool active = false;
    };
    ColumnSelection m_columnSelection;
    void paintColumnSelection();

    // Whitespace / EOL / indent guide visualization
    bool m_showWhitespace = false;
    bool m_showEOL = false;
    bool m_showIndentGuide = false;
    void paintWhitespace(QPainter &painter, const Theme &theme);
    void paintEOL(QPainter &painter, const Theme &theme);
    void paintIndentGuides(QPainter &painter, const Theme &theme);

    // Bracket matching
    void matchBrackets();
    int findMatchingBracket(int position, QChar open, QChar close, bool forward) const;
    void updateExtraSelections();
    QList<QTextEdit::ExtraSelection> m_bracketSelections;
    QList<QTextEdit::ExtraSelection> m_markSelections;
    QList<QTextEdit::ExtraSelection> m_diagnosticSelections;

    // Auto-close brackets
    bool m_autoCloseBrackets = true;
    bool shouldAutoClose(const QTextCursor &cursor) const;
    bool isInsideString(const QTextCursor &cursor) const;

    // Rainbow brackets
    bool m_rainbowBrackets = false;
    QList<QTextEdit::ExtraSelection> m_rainbowSelections;
    void updateRainbowBrackets();
    int m_cachedRainbowFirstBlock = -1;
    int m_cachedRainbowDepth = 0;

    QString getCommentString() const;

    // Auto-completion
    void triggerCompletion();
    QVector<SimpleCompletionItem> gatherCompletions(const QString &prefix);
    QVector<SimpleCompletionItem> gatherPathCompletions(const QString &prefix);
    static int fuzzyMatchScore(const QString &candidate, const QString &pattern);
    QVector<SimpleCompletionItem> getSnippetsForLanguage(const QString &language);
    bool tryExpandSnippet();
    QTimer *m_completionTimer = nullptr;
    CompletionPopup *m_completionPopup = nullptr;
    int m_consecutiveWordChars = 0;

    // Multi-cursor editing
    QVector<QTextCursor> m_extraCursors;
    QList<QTextEdit::ExtraSelection> m_multiCursorSelections;
    bool m_altClickPending = false;
    QPoint m_altClickPos;
    bool m_inMultiCursorEdit = false;
    void clearExtraCursors();
    void applyMultiCursorEdit(QKeyEvent *event);
    void updateMultiCursorSelections();

    // Arabic RTL support
    void updateTextDirection();
    bool applyBlockDirection(const QTextBlock &block);
    QTimer *m_rtlTimer = nullptr;
    bool m_hasArabicContent = false;

    // Git gutter
    GitGutter *m_gitGutter = nullptr;
    QTimer *m_gitGutterTimer = nullptr;
    void updateGitGutter();
};

#endif // EDITOR_H
