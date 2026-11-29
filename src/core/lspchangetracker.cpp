#include "lspchangetracker.h"

#include "textbuffer.h"

#include <QObject>

LspChangeTracker::LspChangeTracker(TextBuffer *buffer)
{
    attach(buffer);
}

LspChangeTracker::~LspChangeTracker()
{
    QObject::disconnect(m_connection);
}

QVector<LspContentChange> LspChangeTracker::takePending()
{
    QVector<LspContentChange> taken;
    taken.swap(m_pending);
    return taken;
}

bool LspChangeTracker::hasPending() const
{
    return !m_pending.isEmpty();
}

void LspChangeTracker::resetToFullText(TextBuffer *buffer, const QString &text)
{
    attach(buffer);
    m_pending.clear();
    LspContentChange whole;
    whole.full = true;
    whole.text = text;
    m_pending.append(whole);
}

void LspChangeTracker::attach(TextBuffer *buffer)
{
    QObject::disconnect(m_connection);
    m_buffer = buffer;
    if (!buffer)
        return;
    // Direct: the change must be read inside the edit, before the next one.
    m_connection = QObject::connect(buffer, &TextBuffer::changed, buffer,
                                    [this](const BufferChange &change) { onChange(change); },
                                    Qt::DirectConnection);
}

// Spec 3.8.1: BeforeDelete reads the range while it still exists, DeleteText
// queues it with no text, InsertText queues an empty range at the insert
// position with the inserted text. The text before an insert is unchanged, so
// its start reads the same after the insert as before it.
void LspChangeTracker::onChange(const BufferChange &change)
{
    switch (change.kind) {
    case BufferChange::BeforeDelete:
        positionOf(change.position, &m_deleteStartLine, &m_deleteStartChar);
        positionOf(change.position + change.length, &m_deleteEndLine, &m_deleteEndChar);
        break;
    case BufferChange::Deleted:
        m_pending.append({false, m_deleteStartLine, m_deleteStartChar, m_deleteEndLine, m_deleteEndChar, QString()});
        break;
    case BufferChange::Inserted: {
        LspContentChange insert;
        positionOf(change.position, &insert.startLine, &insert.startChar);
        insert.endLine = insert.startLine;
        insert.endChar = insert.startChar;
        insert.text = QString::fromUtf8(change.text.constData(), change.text.size());
        m_pending.append(insert);
        break;
    }
    }
}

// Lines from 0; the character is the UTF-16 count from the line's start
// (Document::CountUTF16, the function behind SCI_COUNTCODEUNITS).
void LspChangeTracker::positionOf(qint64 bytePos, int *line, int *utf16Char) const
{
    const qint64 l = m_buffer->lineFromPosition(bytePos);
    *line = int(l);
    *utf16Char = int(m_buffer->countUtf16(m_buffer->lineStart(l), bytePos));
}
