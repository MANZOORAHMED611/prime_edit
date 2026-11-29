#ifndef LSPCHANGETRACKER_H
#define LSPCHANGETRACKER_H

#include <QMetaObject>
#include <QPointer>
#include <QString>
#include <QVector>

class TextBuffer;
struct BufferChange;

// One LSP TextDocumentContentChangeEvent (spec 3.8.1). Lines from 0 and
// characters in UTF-16 code units, the LSP default encoding. full: the whole
// text with no range, which incremental sync also accepts (a reload).
struct LspContentChange {
    bool full = false;
    int startLine = 0;
    int startChar = 0;
    int endLine = 0;
    int endChar = 0;
    QString text;
};

// Records every edit of one document's buffer as a ranged LSP change, in the
// order it happened, until the bridge takes them. It hears TextBuffer::changed,
// which is document level, so one stream serves every view of the document.
// Notifications arrive synchronously inside the edit: the tracker only reads
// positions and appends. It does no I/O and never writes to the buffer.
class LspChangeTracker
{
public:
    explicit LspChangeTracker(TextBuffer *buffer);
    ~LspChangeTracker();

    LspChangeTracker(const LspChangeTracker &) = delete;
    LspChangeTracker &operator=(const LspChangeTracker &) = delete;

    QVector<LspContentChange> takePending();
    bool hasPending() const;

    // After a load replaced the document's buffer: listen to the new one and
    // queue its whole text as one change with no range. That change supersedes
    // everything still pending, which described the old buffer.
    void resetToFullText(TextBuffer *buffer, const QString &text);

private:
    void attach(TextBuffer *buffer);
    void onChange(const BufferChange &change);
    void positionOf(qint64 bytePos, int *line, int *utf16Char) const;

    QPointer<TextBuffer> m_buffer;
    QMetaObject::Connection m_connection;
    QVector<LspContentChange> m_pending;
    // Filled at BeforeDelete, the last moment the deleted range can be read.
    int m_deleteStartLine = 0;
    int m_deleteStartChar = 0;
    int m_deleteEndLine = 0;
    int m_deleteEndChar = 0;
};

#endif // LSPCHANGETRACKER_H
