// Editor core: attaching to the Document's buffer, view set-up, settings,
// Scintilla notifications and the facade signals. Spec
// 2026-11-28-scintilla-migration.md, 3.2 and 3.7.
#include "editor.h"
#include "editorids.h"
#include "theme.h"
#include "core/document.h"
#include "core/textbuffer.h"
#include "syntax/lexercatalog.h"
#include "syntax/themestylemap.h"
#include "utils/settings.h"

#include <QFont>
#include <QHash>
#include <QSignalBlocker>

using namespace EditorIds;

namespace {

// Views per Scintilla document in this process (GUI thread only).
QHash<void *, int> &viewCounts()
{
    static QHash<void *, int> counts;
    return counts;
}

void releaseView(void *doc)
{
    if (doc && --viewCounts()[doc] <= 0)
        viewCounts().remove(doc);
}

} // namespace

Editor::Editor(Document *document, QWidget *parent)
    : ScintillaEdit(parent)
    , m_document(document)
{
    setFrameShape(QFrame::NoFrame);
    m_tabWidth = Settings::instance().tabWidth();
    m_insertSpaces = Settings::instance().insertSpaces();
    setupView();
    attachBuffer();
    applySettings();
    setupTimers();
    connectSignals();
    m_lastCanUndo = canUndo();
    m_lastCanRedo = canRedo();
}

Editor::~Editor()
{
    if (m_attachedDoc)
        send(SCI_RELEASELINECHARACTERINDEX, SC_LINECHARACTERINDEX_UTF16);
    releaseView(m_attachedDoc);
}

// The Document's buffer is the only copy of the text; this view holds one
// reference to it. Applies no SyncTarget (D1). Called again after a load
// replaced the buffer (bufferReplaced), keeping the caret line if it exists.
void Editor::attachBuffer()
{
    TextBuffer *buffer = m_document ? m_document->buffer() : nullptr;
    if (!buffer || buffer->docPointer() == m_attachedDoc)
        return;
    const int line = m_attachedDoc ? currentLine() : 1;
    if (m_attachedDoc)
        send(SCI_RELEASELINECHARACTERINDEX, SC_LINECHARACTERINDEX_UTF16);
    releaseView(m_attachedDoc);
    m_attachedDoc = buffer->docPointer();
    send(SCI_SETDOCPOINTER, 0, reinterpret_cast<sptr_t>(m_attachedDoc));
    send(SCI_ALLOCATELINECHARACTERINDEX, SC_LINECHARACTERINDEX_UTF16);
    // The first view of a clean document starts with no undo history, as a
    // new QPlainTextEdit did. Never on a modified one (emptying the history
    // moves the save point, which would fake clean, I2), and never for a
    // second view, which shares the first one's history (C6).
    if (++viewCounts()[m_attachedDoc] == 1 && buffer->isSavePoint())
        send(SCI_EMPTYUNDOBUFFER);
    applyDocumentSettings();
    if (line > 1 && line <= lineCount())
        send(SCI_GOTOLINE, line - 1);
    updateMarginWidths();
    notifyCaret();
}

// Tab, EOL and lexer settings live on the Scintilla document, so they are set
// again whenever this view attaches to a new one.
void Editor::applyDocumentSettings()
{
    send(SCI_SETTABWIDTH, m_tabWidth);
    send(SCI_SETUSETABS, !m_insertSpaces);
    send(SCI_SETTABINDENTS, 1);
    send(SCI_SETBACKSPACEUNINDENTS, 1);
    send(SCI_SETEOLMODE, SC_EOL_LF);  // B3: typed Enter inserts LF
    updateEolRepresentation();
    applyLanguage();
}

void Editor::setupView()
{
    send(SCI_SETPASTECONVERTENDINGS, 1);
    send(SCI_SETLINEENDTYPESALLOWED, SC_LINE_END_TYPE_DEFAULT);  // D11
    send(SCI_SETMULTIPLESELECTION, 1);
    send(SCI_SETADDITIONALSELECTIONTYPING, 1);
    send(SCI_SETMULTIPASTE, SC_MULTIPASTE_EACH);
    send(SCI_SETVIRTUALSPACEOPTIONS, SCVS_RECTANGULARSELECTION);
    send(SCI_SETRECTANGULARSELECTIONMODIFIER, SCMOD_ALT);
    send(SCI_SETMOUSEDWELLTIME, 500);
    send(SCI_SETIDLESTYLING, SC_IDLESTYLING_TOVISIBLE);
    send(SCI_SETAUTOMATICFOLD, SC_AUTOMATICFOLD_SHOW | SC_AUTOMATICFOLD_CLICK | SC_AUTOMATICFOLD_CHANGE);
    send(SCI_SETFOLDFLAGS, SC_FOLDFLAG_LINEAFTER_CONTRACTED);
    send(SCI_SETSCROLLWIDTHTRACKING, 1);
    send(SCI_SETSCROLLWIDTH, 1);
    send(SCI_SETCARETWIDTH, 2);
    send(SCI_SETENDATLASTLINE, 0);
    send(SCI_SETMODEVENTMASK, SC_MOD_INSERTTEXT | SC_MOD_DELETETEXT | SC_MOD_CONTAINER | SC_PERFORMED_UNDO
                                  | SC_PERFORMED_REDO);
    for (int ind = IND_DIAG_ERROR; ind <= IND_DIAG_HINT; ++ind)
        send(SCI_INDICSETSTYLE, ind, INDIC_SQUIGGLE);
    send(SCI_INDICSETFORE, IND_DIAG_ERROR, 0x0000FF);    // BGR: red
    send(SCI_INDICSETFORE, IND_DIAG_WARNING, 0x00A5FF);  // orange
    send(SCI_INDICSETFORE, IND_DIAG_INFO, 0xFF0000);     // blue
    send(SCI_INDICSETFORE, IND_DIAG_HINT, 0x808080);     // grey
    send(SCI_INDICSETSTYLE, IND_FIND_MARK, INDIC_ROUNDBOX);
    send(SCI_INDICSETALPHA, IND_FIND_MARK, 110);
    send(SCI_INDICSETUNDER, IND_FIND_MARK, 1);
    setupMargins();
    setupMarkers();
    setupKeyBindings();
    const Document::FileMode mode = m_document ? m_document->fileMode() : Document::SmallFile;
    // A LargeFile view is read-only and up to 2^31 UTF-16 units: no wrap.
    const bool wrap = mode != Document::LargeFile && Settings::instance().wordWrap();
    send(SCI_SETWRAPMODE, wrap ? SC_WRAP_WORD : SC_WRAP_NONE);
    m_lineNumbersVisible = Settings::instance().showLineNumbers();
}

// Home and End as Notepad++ binds them (Parameters.cpp, scintKeyDefs): on a
// wrapped line they stop at the visual row first, and pressed again go to the
// logical line's first non-blank or end. Without wrap they are VCHOME and
// LINEEND. Alt (display row), Alt+Shift (rectangle) and Ctrl keep
// Scintilla's defaults, which are Notepad++'s too.
void Editor::setupKeyBindings()
{
    constexpr int shift = SCMOD_SHIFT << 16;
    send(SCI_ASSIGNCMDKEY, SCK_HOME, SCI_VCHOMEWRAP);
    send(SCI_ASSIGNCMDKEY, SCK_HOME + shift, SCI_VCHOMEWRAPEXTEND);
    send(SCI_ASSIGNCMDKEY, SCK_END, SCI_LINEENDWRAP);
    send(SCI_ASSIGNCMDKEY, SCK_END + shift, SCI_LINEENDWRAPEXTEND);
}

void Editor::setupTimers()
{
    m_completionTimer = new QTimer(this);
    m_completionTimer->setSingleShot(true);
    m_completionTimer->setInterval(300);
    connect(m_completionTimer, &QTimer::timeout, this, &Editor::triggerCompletion);

    m_gitGutter = new GitGutter(this);
    m_gitGutterTimer = new QTimer(this);
    m_gitGutterTimer->setSingleShot(true);
    m_gitGutterTimer->setInterval(1000);
    connect(m_gitGutterTimer, &QTimer::timeout, this, &Editor::updateGitGutter);
    connect(m_gitGutter, &GitGutter::gutterUpdated, this, &Editor::applyGitMarkers);
    connect(this, &Editor::textChanged, m_gitGutterTimer, qOverload<>(&QTimer::start));
}

void Editor::connectSignals()
{
    connect(this, &ScintillaEditBase::notify, this, &Editor::onNotify);
    connect(this, &ScintillaEditBase::dwellStart, this, &Editor::showDiagnosticTip);
    connect(this, &ScintillaEditBase::dwellEnd, this, [this]() { send(SCI_CALLTIPCANCEL); });
    if (m_document) {
        connect(m_document, &Document::languageChanged, this, &Editor::applyLanguage);
        connect(m_document, &Document::bufferReplaced, this, &Editor::attachBuffer);
        connect(m_document, &Document::lineEndingChanged, this, &Editor::updateEolRepresentation);
        // A conversion adds an undo step without a text notification.
        connect(m_document, &Document::lineEndingChanged, this, &Editor::notifyUndoState);
    }
    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this, &Editor::applyLook);
    connect(&Settings::instance(), &Settings::fontChanged, this, &Editor::applySettings);
    connect(&Settings::instance(), &Settings::tabSettingsChanged, this, &Editor::applySettings);
}

// The Settings font on STYLE_DEFAULT, copied to every style (the lexer's
// styles too), then the look (ThemeStyleMap).
void Editor::applySettings()
{
    const QFont font = Settings::instance().font();
    const QByteArray family = font.family().toUtf8();
    send(SCI_STYLESETFONT, STYLE_DEFAULT, reinterpret_cast<sptr_t>(family.constData()));
    send(SCI_STYLESETSIZEFRACTIONAL, STYLE_DEFAULT, sptr_t(qMax(1.0, font.pointSizeF()) * SC_FONT_SIZE_MULTIPLIER));
    m_tabWidth = Settings::instance().tabWidth();
    m_insertSpaces = Settings::instance().insertSpaces();
    send(SCI_SETTABWIDTH, m_tabWidth);
    send(SCI_SETUSETABS, !m_insertSpaces);
    applyLook();
}

// Styles, gutter, markers and indicators from the current Theme
// (ThemeStyleMap, spec 3.6), then margin widths for the font just set.
void Editor::applyLook()
{
    ThemeStyleMap::apply(this, ThemeManager::instance().currentTheme(), Settings::instance().font());
    updateMarginWidths();
}

void Editor::applyLanguage()
{
    if (!m_document)
        return;
    LexerCatalog::apply(this, m_document->language(), m_document->fileMode());
}

void Editor::setLanguage(const QString &language)
{
    if (m_document)
        m_document->setLanguage(language);  // languageChanged applies the lexer
}

QString Editor::language() const
{
    return m_document ? m_document->language() : QString();
}

// C3: the buffer is LF-only, so the Show EOL marker names the ending the file
// will be saved with.
void Editor::updateEolRepresentation()
{
    const Document::LineEnding ending = m_document ? m_document->lineEnding() : Document::Unix;
    const char *name = ending == Document::Windows ? "CRLF" : ending == Document::ClassicMac ? "CR" : "LF";
    send(SCI_SETREPRESENTATION, reinterpret_cast<uptr_t>("\n"), reinterpret_cast<sptr_t>(name));
}

QString Editor::indentString() const
{
    return m_insertSpaces ? QString(m_tabWidth, QLatin1Char(' ')) : QStringLiteral("\t");
}

void Editor::onNotify(Scintilla::NotificationData *scn)
{
    switch (static_cast<int>(scn->nmhdr.code)) {
    case SCN_MODIFIED:
        onModified(scn);
        break;
    case SCN_UPDATEUI:
        onUpdateUi();
        break;
    case SCN_CHARADDED:
        onCharAdded(scn->ch);
        break;
    case SCN_MARGINCLICK:
        onMarginClick(scn->position, scn->margin);
        break;
    default:
        break;
    }
}

// Synchronous, inside the edit: only reads state and emits. A Replace All
// batch (m_batchEdit) emits once when it ends instead. A container action is
// a removeLines group being undone or redone (its bookmarks).
void Editor::onModified(const Scintilla::NotificationData *scn)
{
    const int type = static_cast<int>(scn->modificationType);
    if (type & SC_MOD_CONTAINER)
        restoreBookmarkSnapshot(scn->token, type & SC_PERFORMED_UNDO);
    // A step of markers only (an EOL conversion) changes no text.
    if (type & SC_LASTSTEPINUNDOREDO)
        notifyUndoState();
    if (!(type & (SC_MOD_INSERTTEXT | SC_MOD_DELETETEXT)) || m_batchEdit)
        return;
    if (scn->linesAdded != 0)
        updateMarginWidths();
    emit textChanged();
    notifyUndoState();
}

void Editor::onUpdateUi()
{
    updateBraceMatch();
    notifyCaret();
}

// D2 rule: a caret that moved into hidden text reveals it. A fold made around
// a caret that stays put is left alone. Select All (a single selection of the
// whole document, from any path) reveals nothing: it spans the hidden text and
// keeps every fold collapsed, as 1.0.2 and Notepad++ do (SB6).
void Editor::notifyCaret()
{
    const sptr_t caret = send(SCI_GETCURRENTPOS);
    const sptr_t anchor = send(SCI_GETANCHOR);
    if (caret == m_lastCaret && anchor == m_lastAnchor)
        return;
    const bool selectionWas = m_lastCaret != m_lastAnchor;
    m_lastCaret = caret;
    m_lastAnchor = anchor;
    const bool wholeDocument = send(SCI_GETSELECTIONS) == 1 && qMin(caret, anchor) == 0
                            && qMax(caret, anchor) == send(SCI_GETLENGTH);
    if (!wholeDocument && !send(SCI_GETALLLINESVISIBLE))
        revealRange(qMin(caret, anchor), qMax(caret, anchor));
    emit cursorPositionChanged();
    if (selectionWas || caret != anchor)
        emit selectionChanged();
}

void Editor::notifyUndoState()
{
    const bool undo = canUndo();
    const bool redo = canRedo();
    if (undo != m_lastCanUndo)
        emit undoAvailable(m_lastCanUndo = undo);
    if (redo != m_lastCanRedo)
        emit redoAvailable(m_lastCanRedo = redo);
}

// Auto-indent (row 30): a new line takes the previous line's indentation.
void Editor::onCharAdded(int ch)
{
    if (ch == '\n' && !isReadOnly())
        autoIndentNewLines();
}

void Editor::syncToDocument()
{
    // Nothing to copy: the view shows the Document's own buffer (spec 3.2).
}

void Editor::syncFromDocument()
{
    attachBuffer();
}

// The Document's flags are the only ones (spec 3.2). Preserve records the
// content and draft state and restores it after the edit.
void Editor::runSyncedEdit(SyncTarget target, const std::function<void()> &edit)
{
    TextBuffer *buffer = m_document ? m_document->buffer() : nullptr;
    const bool wasClean = buffer && buffer->isSavePoint() && !isContentModified();
    const bool wasModified = isContentModified();
    {
        // Preserve ends where it started, so the Document reports nothing on
        // the way (the old m_syncing guard). Its only caller is a test (3.2).
        const QSignalBlocker quiet(target == SyncTarget::Preserve ? m_document : nullptr);
        if (edit)
            edit();
        attachBuffer();
        if (!m_document)
            return;
        if (target == SyncTarget::Preserve) {
            if (wasClean)
                m_document->buffer()->setSavePoint();
            else if (wasModified && !isContentModified())
                m_document->setModified(true);
            return;
        }
    }
    if (target == SyncTarget::Clean) {
        m_document->setModified(false);
    } else {
        m_document->setModified(true);
    }
}

void Editor::setPlainText(const QString &text)
{
    runSyncedEdit(SyncTarget::Clean, [this, &text]() {
        if (m_document)
            m_document->replaceContent(text);
    });
    send(SCI_EMPTYUNDOBUFFER);
    send(SCI_GOTOPOS, 0);
    notifyUndoState();
    notifyCaret();
}
