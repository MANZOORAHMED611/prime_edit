#include "textbuffer.h"

#include <QMetaMethod>

// Scintilla's internal headers need these in this order (as in
// ScintillaDocument.cpp, which builds a Document the same way).
#include <cstdint>
#include <cstdlib>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "ScintillaTypes.h"
#include "ILoader.h"
#include "ILexer.h"
#include "Debugging.h"
#include "CharacterCategoryMap.h"
#include "Position.h"
#include "SplitVector.h"
#include "Partitioning.h"
#include "RunStyles.h"
#include "CellBuffer.h"
#include "CharClassify.h"
#include "Decoration.h"
#include "CaseFolder.h"
#include "Document.h"

namespace SI = Scintilla::Internal;
using Scintilla::FlagSet;
using Scintilla::ModificationFlags;

namespace {

constexpr qint64 kLoadChunk = 16 * 1024 * 1024;

// Spec 3.2: Allocate, undo off, AddData in chunks, ConvertToDocument, undo on,
// UTF-8, save point, then the UTF-16 index (4.1) in one pass over the text.
bool loadInto(SI::Document *doc, const QByteArray &utf8)
{
    doc->Allocate(utf8.size());
    doc->SetUndoCollection(false);
    Scintilla::ILoader *loader = doc;
    for (qint64 at = 0; at < utf8.size(); at += kLoadChunk) {
        const qint64 n = qMin(kLoadChunk, utf8.size() - at);
        if (loader->AddData(utf8.constData() + at, n) != static_cast<int>(Scintilla::Status::Ok))
            return false;
    }
    loader->ConvertToDocument();
    doc->SetUndoCollection(true);
    doc->SetDBCSCodePage(Scintilla::CpUtf8);
    doc->SetSavePoint();
    doc->AllocateLineCharacterIndex(Scintilla::LineCharacterIndexType::Utf16);
    return true;
}

} // namespace

// Turns Scintilla's document notifications into Qt signals. Notifications
// arrive synchronously inside the edit; slots must not edit the buffer.
class TextBuffer::Watcher : public SI::DocWatcher
{
public:
    explicit Watcher(TextBuffer *owner) : m_owner(owner) {}

    void NotifyModifyAttempt(SI::Document *, void *) override {}
    void NotifySavePoint(SI::Document *, void *, bool atSavePoint) override
    {
        emit m_owner->savePointChanged(atSavePoint);
    }
    void NotifyModified(SI::Document *, SI::DocModification mh, void *) override;
    void NotifyDeleted(SI::Document *, void *) noexcept override {}
    void NotifyStyleNeeded(SI::Document *, void *, Sci::Position) override {}
    void NotifyErrorOccurred(SI::Document *, void *, Scintilla::Status) override {}
    void NotifyGroupCompleted(SI::Document *, void *) noexcept override {}

private:
    TextBuffer *m_owner;
};

void TextBuffer::Watcher::NotifyModified(SI::Document *, SI::DocModification mh, void *)
{
    const ModificationFlags flags = mh.modificationType;
    if (FlagSet(flags, ModificationFlags::Container)) {
        emit m_owner->undoMarker(mh.token, FlagSet(flags, ModificationFlags::Undo));
        return;
    }
    BufferChange change;
    if (FlagSet(flags, ModificationFlags::BeforeDelete)) {
        change.kind = BufferChange::BeforeDelete;
    } else if (FlagSet(flags, ModificationFlags::DeleteText)) {
        change.kind = BufferChange::Deleted;
        ++m_owner->m_changeCount;
    } else if (FlagSet(flags, ModificationFlags::InsertText)) {
        change.kind = BufferChange::Inserted;
        ++m_owner->m_changeCount;
    } else {
        return;
    }
    change.position = mh.position;
    change.length = mh.length;
    change.linesAdded = mh.linesAdded;
    change.undoRedo = FlagSet(flags, ModificationFlags::Undo) || FlagSet(flags, ModificationFlags::Redo);
    // Copying inserted text costs as much as the paste; skip it unheard.
    static const QMetaMethod changedSignal = QMetaMethod::fromSignal(&TextBuffer::changed);
    if (!m_owner->isSignalConnected(changedSignal))
        return;
    if (change.kind == BufferChange::Inserted && mh.text)
        change.text = QByteArray(mh.text, mh.length);
    emit m_owner->changed(change);
}

std::unique_ptr<TextBuffer> TextBuffer::fromUtf8(const QByteArray &utf8, BufferOptions options)
{
    const Scintilla::DocumentOption docOptions = options == BufferOptions::StylesNone
        ? Scintilla::DocumentOption::StylesNone | Scintilla::DocumentOption::TextLarge
        : Scintilla::DocumentOption::Default;
    SI::Document *doc = nullptr;
    try {
        doc = new SI::Document(docOptions);
        doc->AddRef();
        if (loadInto(doc, utf8))
            return std::unique_ptr<TextBuffer>(new TextBuffer(doc));
    } catch (const std::bad_alloc &) {
        // Fall through: the caller reports that the file does not fit.
    }
    if (doc)
        doc->Release();
    return nullptr;
}

TextBuffer::TextBuffer(SI::Document *doc) : m_doc(doc), m_watcher(std::make_unique<Watcher>(this))
{
    qRegisterMetaType<BufferChange>();
    m_doc->AddWatcher(m_watcher.get(), nullptr);
}

// Views attached with SCI_SETDOCPOINTER hold their own references, so the
// document outlives this object while any view shows it.
TextBuffer::~TextBuffer()
{
    m_doc->RemoveWatcher(m_watcher.get(), nullptr);
    m_doc->Release();
}

void *TextBuffer::docPointer() const
{
    return m_doc->AsDocumentEditable();
}

qint64 TextBuffer::length() const
{
    return m_doc->LengthNoExcept();
}

const char *TextBuffer::bufferPointer()
{
    return m_doc->BufferPointer();
}

const char *TextBuffer::rangePointer(qint64 pos, qint64 len)
{
    return m_doc->RangePointer(pos, len);
}

void TextBuffer::setSavePoint()
{
    m_doc->SetSavePoint();
}

bool TextBuffer::isSavePoint() const
{
    return m_doc->IsSavePoint();
}

void TextBuffer::setReadOnly(bool readOnly)
{
    m_doc->SetReadOnly(readOnly);
}

bool TextBuffer::isReadOnly() const
{
    return m_doc->IsReadOnly();
}

qint64 TextBuffer::lineFromPosition(qint64 pos) const
{
    return m_doc->SciLineFromPosition(pos);
}

qint64 TextBuffer::lineStart(qint64 line) const
{
    return m_doc->LineStart(line);
}

qint64 TextBuffer::countUtf16(qint64 from, qint64 to) const
{
    return m_doc->CountUTF16(from, to);
}

qint64 TextBuffer::utf16FromPosition(qint64 bytePos) const
{
    const qint64 pos = qBound<qint64>(0, bytePos, length());
    const Sci::Line line = m_doc->SciLineFromPosition(pos);
    return m_doc->IndexLineStart(line, Scintilla::LineCharacterIndexType::Utf16)
        + m_doc->CountUTF16(m_doc->LineStart(line), pos);
}

// Finds the line through the index, then walks it. A unit inside a surrogate
// pair maps to the start of that character.
qint64 TextBuffer::positionFromUtf16(qint64 utf16) const
{
    const qint64 target = qBound<qint64>(0, utf16, utf16Length());
    const Sci::Line line = m_doc->LineFromPositionIndex(target, Scintilla::LineCharacterIndexType::Utf16);
    qint64 remaining = target - m_doc->IndexLineStart(line, Scintilla::LineCharacterIndexType::Utf16);
    qint64 pos = m_doc->LineStart(line);
    const qint64 end = length();
    while (remaining > 0 && pos < end) {
        const qint64 next = m_doc->NextPosition(pos, 1);
        const qint64 units = next - pos > 3 ? 2 : 1;
        if (units > remaining)
            break;
        remaining -= units;
        pos = next;
    }
    return pos;
}

qint64 TextBuffer::utf16Length() const
{
    return utf16FromPosition(length());
}

void TextBuffer::replaceAll(const QByteArray &utf8)
{
    const SI::UndoGroup group(m_doc);
    m_doc->DeleteChars(0, m_doc->LengthNoExcept());
    m_doc->InsertString(0, utf8.constData(), utf8.size());
}

// The undo group ends the previous action's coalescing, so each call is its
// own undo step even when it continues the last insert.
void TextBuffer::insertUtf8(qint64 pos, const QByteArray &utf8)
{
    const SI::UndoGroup group(m_doc);
    m_doc->InsertString(pos, utf8.constData(), utf8.size());
}

void TextBuffer::deleteRange(qint64 pos, qint64 len)
{
    const SI::UndoGroup group(m_doc);
    m_doc->DeleteChars(pos, len);
}

// DeleteUndoHistory alone puts the save point at the empty history, which
// would make the restored text read clean; -1 is "no reachable save point".
void TextBuffer::resetUndoBaseline()
{
    m_doc->DeleteUndoHistory();
    m_doc->SetUndoSavePoint(-1);
}

// AddUndoAction sends no save-point notification of its own, so one is
// sent here when the marker leaves the save point; Document's modified flag
// follows it as it follows an edit.
void TextBuffer::addUndoMarker(qint64 token)
{
    const bool wasSavePoint = m_doc->IsSavePoint();
    m_doc->AddUndoAction(token, false);
    if (wasSavePoint != m_doc->IsSavePoint())
        emit savePointChanged(m_doc->IsSavePoint());
}

bool TextBuffer::undo()
{
    if (!m_doc->CanUndo())
        return false;
    m_doc->Undo();
    return true;
}

bool TextBuffer::redo()
{
    if (!m_doc->CanRedo())
        return false;
    m_doc->Redo();
    return true;
}

bool TextBuffer::canUndo() const
{
    return m_doc->CanUndo();
}

bool TextBuffer::canRedo() const
{
    return m_doc->CanRedo();
}

quint64 TextBuffer::changeCount() const
{
    return m_changeCount;
}
