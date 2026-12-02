#ifndef TEXTBUFFER_H
#define TEXTBUFFER_H

#include <QByteArray>
#include <QMetaType>
#include <QObject>
#include <memory>

namespace Scintilla::Internal {
class Document;
}

// StylesNone also sets TEXT_LARGE (64-bit line partitions). Medium and Large
// documents use it: no style bytes, so about 1.3x the text instead of 2.3x.
enum class BufferOptions { Styled, StylesNone };

// One change, reported synchronously from inside the edit. BeforeDelete is the
// only moment a deleted range can still be read or turned into line/column.
struct BufferChange {
    enum Kind { BeforeDelete, Deleted, Inserted };
    Kind kind = Inserted;
    qint64 position = 0;   // byte offset
    qint64 length = 0;     // bytes
    QByteArray text;       // Inserted only: the inserted bytes
    qint64 linesAdded = 0; // negative when lines were deleted
    bool undoRedo = false;
};
Q_DECLARE_METATYPE(BufferChange)

// The authoritative text of one Document (spec 3.2): one ref-counted Scintilla
// document in UTF-8, built with no view. Editors attach to it with
// SCI_SETDOCPOINTER(0, docPointer()) and the document's reference count keeps
// it alive for every view. This is the only file that includes Scintilla's
// internal headers.
//
// Positions are bytes and 64-bit. Text enters only as valid UTF-8 (B1); the
// UTF-16 conversions rely on that. Edits made through this API respect the
// read-only flag, as Scintilla's own edits do; Document lifts it for its
// programmatic edits.
class TextBuffer : public QObject
{
    Q_OBJECT

public:
    // Loads the bytes in 16 MiB chunks through Scintilla's ILoader face, with
    // undo collection off, then sets the save point and allocates the UTF-16
    // line-character index. Null when memory runs out.
    static std::unique_ptr<TextBuffer> fromUtf8(const QByteArray &utf8, BufferOptions options);
    ~TextBuffer() override;

    TextBuffer(const TextBuffer &) = delete;
    TextBuffer &operator=(const TextBuffer &) = delete;

    // An IDocumentEditable pointer, the form SCI_SETDOCPOINTER casts back from.
    void *docPointer() const;
    qint64 length() const;
    // Valid until the next modification (B2). Closes the gap: may move memory.
    const char *bufferPointer();
    const char *rangePointer(qint64 pos, qint64 len);

    void setSavePoint();
    bool isSavePoint() const;
    void setReadOnly(bool readOnly);
    bool isReadOnly() const;

    qint64 lineFromPosition(qint64 pos) const;
    qint64 lineStart(qint64 line) const;
    // UTF-16 code units in [from, to).
    qint64 countUtf16(qint64 from, qint64 to) const;
    // Through the UTF-16 line-character index: O(log lines + line length).
    qint64 utf16FromPosition(qint64 bytePos) const;
    qint64 positionFromUtf16(qint64 utf16) const;
    qint64 utf16Length() const;

    // Each is one undo action.
    void replaceAll(const QByteArray &utf8);
    void insertUtf8(qint64 pos, const QByteArray &utf8);
    void deleteRange(qint64 pos, qint64 len);

    // Forgets every undo action and makes the save point unreachable: the
    // current text becomes the undo baseline but never reads as saved, until
    // the next setSavePoint (a restored draft, spec 3.3 I2).
    void resetUndoBaseline();

    // A container action (Scintilla's SCI_ADDUNDOACTION) as its own undo
    // step: it leaves the save point like an edit, and undoMarker reports it
    // whenever an Undo or Redo passes it. Negative tokens belong to Document;
    // Editor's bookmark snapshots use positive ones.
    void addUndoMarker(qint64 token);

    bool undo();
    bool redo();
    bool canUndo() const;
    bool canRedo() const;

    // Incremented on every text modification; the B2 debug assertion compares it.
    quint64 changeCount() const;

signals:
    void savePointChanged(bool atSavePoint);
    void changed(const BufferChange &change);
    // From inside the Undo or Redo, before the step is performed (as
    // changed()): slots must not edit the buffer.
    void undoMarker(qint64 token, bool undone);

private:
    class Watcher;
    friend class Watcher;

    TextBuffer(Scintilla::Internal::Document *doc);

    Scintilla::Internal::Document *m_doc = nullptr;
    std::unique_ptr<Watcher> m_watcher;
    quint64 m_changeCount = 0;
};

#endif // TEXTBUFFER_H
