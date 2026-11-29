// The minimap: a second Scintilla view of the active editor's buffer. Spec
// 2026-11-28-scintilla-migration.md, 3.8.3.
#include "documentmap.h"
#include "editor.h"
#include "theme.h"
#include "core/document.h"
#include "core/textbuffer.h"
#include "utils/settings.h"

#include <QMouseEvent>
#include <QPainter>
#include <QTimer>
#include <QWheelEvent>

namespace {
constexpr int kZoom = -10;  // Scintilla clamps the zoomed font at 2 pt
constexpr int kMinBandHeight = 4;
}

DocumentMapWidget::DocumentMapWidget(QWidget *parent)
    : ScintillaEdit(parent)
{
    setMinimumWidth(100);
    setMaximumWidth(150);
    setFrameShape(QFrame::NoFrame);
    setFocusPolicy(Qt::NoFocus);
    setAcceptDrops(false);
    setupView();
    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this, &DocumentMapWidget::scheduleStyleCopy);
    connect(&Settings::instance(), &Settings::fontChanged, this, &DocumentMapWidget::scheduleStyleCopy);
}

DocumentMapWidget::~DocumentMapWidget() = default;

// No margins, caret, scroll bars or popup; no change notifications (the map
// reacts to nothing in the text itself). Read-only is never touched (3.2).
void DocumentMapWidget::setupView()
{
    for (int margin = 0; margin < 5; ++margin)
        send(SCI_SETMARGINWIDTHN, margin, 0);
    send(SCI_SETZOOM, kZoom);
    send(SCI_SETCARETSTYLE, CARETSTYLE_INVISIBLE);
    send(SCI_SETCARETLINEVISIBLE, 0);
    send(SCI_SETVSCROLLBAR, 0);
    send(SCI_SETHSCROLLBAR, 0);
    send(SCI_SETWRAPMODE, SC_WRAP_NONE);
    send(SCI_SETENDATLASTLINE, 0);
    send(SCI_USEPOPUP, SC_POPUP_NEVER);
    send(SCI_SETMODEVENTMASK, 0);
    send(SCI_SETCURSOR, SC_CURSORARROW);
    viewport()->setCursor(Qt::ArrowCursor);
}

void DocumentMapWidget::setEditor(Editor *editor)
{
    for (const QMetaObject::Connection &c : qAsConst(m_connections))
        disconnect(c);
    m_connections.clear();
    m_editor = editor;
    if (m_editor)
        connectEditor();
    attachBuffer();
}

void DocumentMapWidget::connectEditor()
{
    Editor *editor = m_editor;
    m_connections << connect(editor, &QObject::destroyed, this, [this]() { setEditor(nullptr); });
    m_connections << connect(editor, &ScintillaEditBase::verticalScrolled, this, &DocumentMapWidget::syncScroll);
    m_connections << connect(editor, &ScintillaEditBase::linesAdded, this, &DocumentMapWidget::syncScroll);
    m_connections << connect(editor, &ScintillaEditBase::resized, this, &DocumentMapWidget::syncScroll);
    if (Document *doc = editor->document()) {
        m_connections << connect(doc, &Document::bufferReplaced, this, &DocumentMapWidget::attachBuffer);
        m_connections << connect(doc, &Document::languageChanged, this, &DocumentMapWidget::scheduleStyleCopy);
    }
}

// Holds one reference to the editor's Scintilla document (3.2), or to a fresh
// empty one when there is no editor, so a closed document is never kept alive.
void DocumentMapWidget::attachBuffer()
{
    Document *doc = m_editor ? m_editor->document() : nullptr;
    TextBuffer *buffer = doc ? doc->buffer() : nullptr;
    void *target = buffer ? buffer->docPointer() : nullptr;
    if (target != m_attachedDoc || !target) {
        send(SCI_SETDOCPOINTER, 0, reinterpret_cast<sptr_t>(target));
        m_attachedDoc = target;
    }
    copyStyles();
    syncScroll();
}

// Style definitions belong to each view, not to the document, so the map
// copies the editor's: the lexer colours, bold and italic, font and size.
void DocumentMapWidget::copyStyles()
{
    m_styleCopyPending = false;
    if (!m_editor)
        return;
    for (int style = 0; style <= STYLE_MAX; ++style) {
        send(SCI_STYLESETFORE, style, m_editor->send(SCI_STYLEGETFORE, style));
        send(SCI_STYLESETBACK, style, m_editor->send(SCI_STYLEGETBACK, style));
        send(SCI_STYLESETBOLD, style, m_editor->send(SCI_STYLEGETBOLD, style));
        send(SCI_STYLESETITALIC, style, m_editor->send(SCI_STYLEGETITALIC, style));
        send(SCI_STYLESETSIZEFRACTIONAL, style, m_editor->send(SCI_STYLEGETSIZEFRACTIONAL, style));
        QByteArray font(int(m_editor->send(SCI_STYLEGETFONT, style)), '\0');
        m_editor->send(SCI_STYLEGETFONT, style, reinterpret_cast<sptr_t>(font.data()));
        send(SCI_STYLESETFONT, style, reinterpret_cast<sptr_t>(font.constData()));
    }
    viewport()->update();
}

// Theme, font and language changes restyle the editor in its own slots; the
// copy runs after them, on the next turn of the event loop.
void DocumentMapWidget::scheduleStyleCopy()
{
    if (m_styleCopyPending)
        return;
    m_styleCopyPending = true;
    QTimer::singleShot(0, this, &DocumentMapWidget::copyStyles);
}

int DocumentMapWidget::lineHeight() const
{
    return qMax(1, int(send(SCI_TEXTHEIGHT, 0)));
}

// The map's first line slides with the editor's, so the band reaches the map's
// bottom exactly when the editor reaches the end. Document lines throughout:
// the map has no folding and no wrap.
DocumentMapWidget::Band DocumentMapWidget::band() const
{
    Band b;
    if (!m_editor)
        return b;
    const int lh = lineHeight();
    const int total = int(send(SCI_GETLINECOUNT));
    const int mapLines = qMax(1, viewport()->height() / lh);
    const int editorLines = qMax(1, m_editor->linesOnScreen());
    const int first = int(m_editor->send(SCI_DOCLINEFROMVISIBLE, m_editor->firstVisibleLine()));
    if (total > mapLines && total > editorLines) {
        const double ratio = double(first) / double(total - editorLines);
        b.mapFirst = qBound(0, int(ratio * (total - mapLines) + 0.5), total - mapLines);
    }
    b.top = (first - b.mapFirst) * lh;
    b.height = qMax(kMinBandHeight, qMin(editorLines * lh, viewport()->height()));
    return b;
}

void DocumentMapWidget::syncScroll()
{
    if (!m_editor)
        return;
    send(SCI_SETFIRSTVISIBLELINE, band().mapFirst);
    viewport()->update();  // a Scintilla scroll blits the old band along
}

// Centres the band on y: the inverse of band(), so a drag is stable.
void DocumentMapWidget::scrollEditorTo(int y)
{
    if (!m_editor)
        return;
    const int lh = lineHeight();
    const int total = int(send(SCI_GETLINECOUNT));
    const int editorLines = qMax(1, m_editor->linesOnScreen());
    const Band b = band();
    const int track = viewport()->height() - b.height;
    int line = 0;
    if (total <= viewport()->height() / lh || track <= 0)
        line = y / lh - editorLines / 2;
    else
        line = int(double(y - b.height / 2) / track * (total - editorLines) + 0.5);
    line = qBound(0, line, qMax(0, total - 1));
    m_editor->setFirstVisibleLine(int(m_editor->send(SCI_VISIBLEFROMDOCLINE, line)));
}

void DocumentMapWidget::paintEvent(QPaintEvent *event)
{
    ScintillaEdit::paintEvent(event);
    if (!m_editor)
        return;
    const Band b = band();
    QPainter painter(viewport());
    const QColor accent = palette().color(QPalette::Highlight);
    QColor fill = accent;
    fill.setAlpha(60);
    painter.fillRect(QRect(0, b.top, viewport()->width(), b.height), fill);
    QColor edge = accent;
    edge.setAlpha(160);
    painter.setPen(edge);
    painter.drawRect(QRect(0, b.top, viewport()->width() - 1, b.height - 1));
}

void DocumentMapWidget::resizeEvent(QResizeEvent *event)
{
    ScintillaEdit::resizeEvent(event);
    syncScroll();
}

// The mouse only ever scrolls the editor: no caret, no selection, no drag.
void DocumentMapWidget::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton)
        scrollEditorTo(event->position().toPoint().y());
    event->accept();
}

void DocumentMapWidget::mouseMoveEvent(QMouseEvent *event)
{
    if (event->buttons() & Qt::LeftButton)
        scrollEditorTo(event->position().toPoint().y());
    event->accept();
}

void DocumentMapWidget::mouseReleaseEvent(QMouseEvent *event) { event->accept(); }

void DocumentMapWidget::mouseDoubleClickEvent(QMouseEvent *event) { mousePressEvent(event); }

void DocumentMapWidget::wheelEvent(QWheelEvent *event)
{
    if (m_editor)
        m_editor->send(SCI_LINESCROLL, 0, -3 * event->angleDelta().y() / 120);
    event->accept();
}

void DocumentMapWidget::keyPressEvent(QKeyEvent *event) { event->accept(); }

void DocumentMapWidget::contextMenuEvent(QContextMenuEvent *event) { event->accept(); }
