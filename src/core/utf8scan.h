#ifndef UTF8SCAN_H
#define UTF8SCAN_H

#include <QByteArray>
#include <QString>

// Byte-level passes over loaded text (spec 3.5). Every pass but reflow and
// convertEols works in place or reads only, so the load path holds one array.
// CR, LF and NUL are single bytes in UTF-8, so each pass gives the same answer
// as the QString code it replaces (Document::detectLineEnding,
// normalizeLineEndings, adoptLineEndings' NUL check).
namespace Utf8Scan {

struct Validation {
    bool valid = false;
    qint64 utf16Length = 0; // meaningful only when valid
};

// Strict: rejects overlongs, surrogates, values above U+10FFFF and truncated
// sequences. The verdict equals TextCodec::decode(bytes, "UTF-8").lossless.
Validation validate(const char *data, qint64 size);

struct EolCounts {
    qint64 crlf = 0;
    qint64 lf = 0;
    qint64 cr = 0;
};

// Rewrites CRLF and lone CR as LF in place and shrinks the array. Counts each
// kind exactly as Document::detectLineEnding does.
EolCounts normaliseEols(QByteArray &bytes);

// True when a NUL byte sits beside CR or LF: UTF-16 text read as 8-bit (T1.8).
bool hasNulBesideLineBreak(const char *data, qint64 size);

// The longest line in bytes, line breaks excluded (CR, LF or CRLF).
qint64 longestLine(const char *data, qint64 size);

// Breaks every line longer than width bytes by inserting LF once width bytes
// have been copied, at the next code-point boundary (never before a
// continuation byte).
QByteArray reflow(const QByteArray &bytes, qint64 width);

// One pass: CRLF, CR and LF each become ending (byte-identical to
// normalizeLineEndings on the decoded text). prefix (a BOM) is written at the
// start of the same array, so the result is the only copy.
QByteArray convertEols(const char *data, qint64 size, const QByteArray &ending,
                       const QByteArray &prefix = QByteArray());

// The largest length <= size that does not split a character of the named
// encoding: UTF-8 never before a continuation byte; UTF-16 even and never
// between a high and a low surrogate; UTF-32 a multiple of 4. Any other
// encoding keeps size.
qint64 previewCut(const char *data, qint64 size, const QByteArray &encodingBase);

// Buffer text as a QString. Exactly QString::fromUtf8, except that leading
// EF BB BF stays U+FEFF: in the buffer it is a character of the text (a file
// BOM is stripped at load and written back at save), and fromUtf8 would drop
// it silently (A2). Use for every buffer-to-QString conversion of content.
QString toQString(const char *data, qint64 size);
inline QString toQString(const QByteArray &bytes) { return toQString(bytes.constData(), bytes.size()); }

} // namespace Utf8Scan

#endif // UTF8SCAN_H
