// Document's programmatic edits, modified flags and file-info accessors
// (spec 3.2). Moved out of document.cpp unchanged to keep each file under 500
// lines.
#include "document.h"
#include "textbuffer.h"

#include <QFileInfo>

namespace {
// Lifts the buffer's read-only flag for one programmatic edit (spec 3.2):
// read-only blocks user edits only, as it always has.
class ReadOnlyLift
{
public:
    explicit ReadOnlyLift(TextBuffer *buffer) : m_buffer(buffer), m_was(buffer->isReadOnly())
    {
        if (m_was)
            m_buffer->setReadOnly(false);
    }
    ~ReadOnlyLift()
    {
        if (m_was)
            m_buffer->setReadOnly(true);
    }
    ReadOnlyLift(const ReadOnlyLift &) = delete;
    ReadOnlyLift &operator=(const ReadOnlyLift &) = delete;

private:
    TextBuffer *m_buffer;
    bool m_was;
};

} // namespace

// Holds modifiedChanged while an operation moves several of the three flags,
// then reports the net change once (or nothing, when there is none).
class ModifiedSignalHold
{
public:
    explicit ModifiedSignalHold(Document *doc) : m_doc(doc) { ++m_doc->m_signalHold; }
    ~ModifiedSignalHold()
    {
        --m_doc->m_signalHold;
        m_doc->refreshModified();
    }
    ModifiedSignalHold(const ModifiedSignalHold &) = delete;
    ModifiedSignalHold &operator=(const ModifiedSignalHold &) = delete;

private:
    Document *m_doc;
};

QString Document::fileName() const
{
    if (m_filePath.isEmpty()) {
        return QString();
    }
    return QFileInfo(m_filePath).fileName();
}

QString Document::displayName() const
{
    if (m_filePath.isEmpty()) {
        return m_untitledName.isEmpty() ? tr("Untitled") : m_untitledName;
    }
    return fileName();
}

// A partial view cannot be saved, so a conversion would only mark it modified
// with no way to write it.
void Document::setEncoding(const QString &encoding)
{
    if (isPartialView())
        return;
    if (m_encoding != encoding) {
        m_encoding = encoding;
        m_forcedEncoding.clear();  // a conversion: reload detects again
        setFormatDirty(true);
        emit encodingChanged(m_encoding);
    }
}

void Document::setInitialEncoding(const QString &encoding)
{
    if (!isUntitled() || isModified() || encoding.isEmpty() || m_encoding == encoding)
        return;
    m_encoding = encoding;
    emit encodingChanged(m_encoding);
}

void Document::setLineEnding(LineEnding ending)
{
    if (isPartialView())
        return;
    if (m_lineEnding != ending) {
        m_lineEnding = ending;
        setFormatDirty(true);
        emit lineEndingChanged(m_lineEnding);
    }
}

namespace {

// A conversion's undo marker: from and to in one negative token (-1..-9).
constexpr int kEndingCount = 3;

qint64 eolMarkerToken(Document::LineEnding from, Document::LineEnding to)
{
    return -(1 + from * kEndingCount + to);
}

bool isEolMarkerToken(qint64 token)
{
    return token <= -1 && token >= -(kEndingCount * kEndingCount);
}

} // namespace

// The buffer holds LF text whatever the ending (spec 3.2), so the conversion
// is a marker in the buffer's undo history, not a text edit.
void Document::convertLineEnding(LineEnding ending)
{
    if (isPartialView() || m_lineEnding == ending)
        return;
    const LineEnding from = m_lineEnding;
    m_lineEnding = ending;
    m_buffer->addUndoMarker(eolMarkerToken(from, ending));
    emit lineEndingChanged(m_lineEnding);
    refreshModified();
}

// Inside Scintilla's Undo or Redo: switches the ending only. The modified
// flag follows when the step ends (the save-point notification).
void Document::onUndoMarker(qint64 token, bool undone)
{
    if (!isEolMarkerToken(token))
        return;
    const qint64 code = -token - 1;
    const auto from = static_cast<LineEnding>(code / kEndingCount);
    const auto to = static_cast<LineEnding>(code % kEndingCount);
    m_lineEnding = undone ? from : to;
    emit lineEndingChanged(m_lineEnding);
}

QString Document::lineEndingString() const
{
    switch (m_lineEnding) {
    case Unix: return "\n";
    case Windows: return "\r\n";
    case ClassicMac: return "\r";
    }
    return "\n";
}

// Programmatic edits (spec 3.2): each is one undoable buffer action that
// ignores read-only, and modified follows the save point. Positions and
// lengths are UTF-16 code units, converted here.
void Document::setText(const QString &text)
{
    {
        const ReadOnlyLift lift(m_buffer.get());
        m_buffer->replaceAll(text.toUtf8());
    }
    emit contentsChanged();
}

void Document::replaceContent(const QString &text)
{
    // Deliberately no contentsChanged and no net modifiedChanged: the bridge
    // copy Editor::syncToDocument makes (spec 3.2, R1-17a) restores the save
    // point when the buffer was at it.
    const ModifiedSignalHold hold(this);
    const bool atSavePoint = m_buffer->isSavePoint();
    const ReadOnlyLift lift(m_buffer.get());
    m_buffer->replaceAll(text.toUtf8());
    if (atSavePoint)
        m_buffer->setSavePoint();
}

void Document::restoreUnsavedText(const QString &text)
{
    {
        const ModifiedSignalHold hold(this);
        const ReadOnlyLift lift(m_buffer.get());
        m_buffer->replaceAll(text.toUtf8());
        m_buffer->resetUndoBaseline();
        m_draftDirty = true;
    }
    emit contentsChanged();
}

void Document::insert(qint64 position, const QString &text)
{
    {
        const ReadOnlyLift lift(m_buffer.get());
        m_buffer->insertUtf8(m_buffer->positionFromUtf16(position), text.toUtf8());
    }
    emit contentsChanged();
}

void Document::remove(qint64 position, qint64 length)
{
    {
        const qint64 start = m_buffer->positionFromUtf16(position);
        const qint64 end = m_buffer->positionFromUtf16(position + length);
        const ReadOnlyLift lift(m_buffer.get());
        m_buffer->deleteRange(start, end - start);
    }
    emit contentsChanged();
}

bool Document::canUndo() const
{
    return m_buffer->canUndo();
}

bool Document::canRedo() const
{
    return m_buffer->canRedo();
}

void Document::undo()
{
    {
        const ReadOnlyLift lift(m_buffer.get());
        m_buffer->undo();
    }
    emit contentsChanged();
}

void Document::redo()
{
    {
        const ReadOnlyLift lift(m_buffer.get());
        m_buffer->redo();
    }
    emit contentsChanged();
}

void Document::setLanguage(const QString &language)
{
    if (m_language != language) {
        m_language = language;
        emit languageChanged(m_language);
    }
}

// Read-only lives on the buffer, so every view of it shares it (spec 3.2).
void Document::setReadOnly(bool readOnly)
{
    m_userReadOnly = readOnly;
    applyReadOnly(readOnly);
}

// The effective flag, without touching the user's choice (load rules, Save As).
void Document::applyReadOnly(bool readOnly)
{
    m_onlyWriteProtected = false;
    m_buffer->setReadOnly(readOnly);
    if (m_readOnly != readOnly) {
        m_readOnly = readOnly;
        emit readOnlyChanged(m_readOnly);
        // Read-only decides whether a missing file counts as modified (spec 3.6).
        if (m_missingOnDisk)
            refreshModified();
    }
}

// false is SyncTarget::Clean: the current text becomes the save point and a
// restored draft stops counting; true is SyncTarget::Modified (a draft).
// The conversion flag is untouched either way. modifiedChanged reports
// isModified(), so a pending conversion keeps the document modified.
void Document::setModified(bool modified)
{
    const ModifiedSignalHold hold(this);
    if (modified) {
        m_draftDirty = true;
    } else {
        m_buffer->setSavePoint();
        m_draftDirty = false;
    }
}

void Document::restoreEncodingChoice(const EncodingChoice &choice)
{
    const bool changed = m_encoding != choice.encoding;
    m_encoding = choice.encoding;
    m_forcedEncoding = choice.forced;
    setFormatDirty(choice.formatDirty);
    if (changed)
        emit encodingChanged(m_encoding);
}

void Document::setFormatDirty(bool dirty)
{
    m_formatDirty = dirty;
    refreshModified();
}
