#include "utf8scan.h"

// SB1 step 1: placeholders so the declarations build (spec 5.2 rule 1).
namespace Utf8Scan {

Validation validate(const char *, qint64)
{
    return {};
}

EolCounts normaliseEols(QByteArray &)
{
    return {};
}

bool hasNulBesideLineBreak(const char *, qint64)
{
    return false;
}

qint64 longestLine(const char *, qint64)
{
    return 0;
}

QByteArray reflow(const QByteArray &bytes, qint64)
{
    return bytes;
}

QByteArray convertEols(const char *, qint64, const QByteArray &)
{
    return QByteArray();
}

qint64 previewCut(const char *, qint64 size, const QByteArray &)
{
    return size;
}

} // namespace Utf8Scan
