#include "textbuffer.h"

// SB1 step 1: placeholders so the declarations build (spec 5.2 rule 1).
class TextBuffer::Watcher
{
};

std::unique_ptr<TextBuffer> TextBuffer::fromUtf8(const QByteArray &, BufferOptions)
{
    return nullptr;
}

TextBuffer::TextBuffer(Scintilla::Internal::Document *doc) : m_doc(doc) {}

TextBuffer::~TextBuffer() = default;

void *TextBuffer::docPointer() const { return nullptr; }
qint64 TextBuffer::length() const { return 0; }
const char *TextBuffer::bufferPointer() { return nullptr; }
const char *TextBuffer::rangePointer(qint64, qint64) { return nullptr; }
void TextBuffer::setSavePoint() {}
bool TextBuffer::isSavePoint() const { return false; }
void TextBuffer::setReadOnly(bool) {}
bool TextBuffer::isReadOnly() const { return false; }
qint64 TextBuffer::lineFromPosition(qint64) const { return 0; }
qint64 TextBuffer::lineStart(qint64) const { return 0; }
qint64 TextBuffer::countUtf16(qint64, qint64) const { return 0; }
qint64 TextBuffer::utf16FromPosition(qint64) const { return 0; }
qint64 TextBuffer::positionFromUtf16(qint64) const { return 0; }
qint64 TextBuffer::utf16Length() const { return 0; }
void TextBuffer::replaceAll(const QByteArray &) {}
void TextBuffer::insertUtf8(qint64, const QByteArray &) {}
void TextBuffer::deleteRange(qint64, qint64) {}
bool TextBuffer::undo() { return false; }
bool TextBuffer::redo() { return false; }
bool TextBuffer::canUndo() const { return false; }
bool TextBuffer::canRedo() const { return false; }
quint64 TextBuffer::changeCount() const { return m_changeCount; }
