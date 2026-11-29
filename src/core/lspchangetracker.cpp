#include "lspchangetracker.h"

#include "textbuffer.h"

// Step 1 (spec 5.2 rule 1): placeholder bodies so test_s3_lsp builds and fails.

LspChangeTracker::LspChangeTracker(TextBuffer *buffer)
{
    Q_UNUSED(buffer);
}

LspChangeTracker::~LspChangeTracker() = default;

QVector<LspContentChange> LspChangeTracker::takePending()
{
    return {};
}

bool LspChangeTracker::hasPending() const
{
    return false;
}

void LspChangeTracker::resetToFullText(TextBuffer *buffer, const QString &text)
{
    Q_UNUSED(buffer);
    Q_UNUSED(text);
}

void LspChangeTracker::attach(TextBuffer *buffer)
{
    Q_UNUSED(buffer);
}

void LspChangeTracker::onChange(const BufferChange &change)
{
    Q_UNUSED(change);
}

void LspChangeTracker::positionOf(qint64 bytePos, int *line, int *utf16Char) const
{
    Q_UNUSED(bytePos);
    *line = 0;
    *utf16Char = 0;
}
