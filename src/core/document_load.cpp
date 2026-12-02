// Document's load pipeline (spec 3.5): tier and budget, whole-file read or
// Preview, strict UTF-8 or decode, line endings, view kind, new buffer.
// Moved out of document.cpp unchanged to keep each file under 500 lines.
#include "document.h"
#include "charsetdetector.h"
#include "textbuffer.h"
#include "textcodec.h"
#include "utf8scan.h"
#include "utils/settings.h"

#include <QFile>
#include <QFileInfo>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <limits>
#include <sys/stat.h>
#include <unistd.h>

namespace {

// The detector reports BOM presence separately; the encoding name carries it
// as a "-BOM" suffix so a save writes the BOM back.
QString detectedEncoding(const QByteArray &data)
{
    const CharsetGuess guess = CharsetDetector::detectCharset(data);
    return guess.hasBom ? guess.name + QStringLiteral("-BOM") : guess.name;
}

} // namespace

namespace {

constexpr qint64 kPreviewBytes = 2 * 1024 * 1024;
constexpr qint64 kProbeBytes = 8192;
constexpr qint64 kReflowWidth = 4096;
const QByteArray kUtf8Bom("\xEF\xBB\xBF", 3);

// Load peak above the baseline per byte of file (spec 3.5.2, R1-7): the read
// array plus the buffer, or for legacy encodings the array, the UTF-16 text
// and the UTF-8 re-encode at once.
double peakFactor(Document::FileMode mode, const QString &encoding)
{
    if (encoding.startsWith(QLatin1String("UTF-16"), Qt::CaseInsensitive))
        return 3.5;
    if (!encoding.startsWith(QLatin1String("UTF-8"), Qt::CaseInsensitive))
        return 5.0;
    return mode == Document::SmallFile ? 3.40 : 2.39;
}

// 60 % of MemAvailable, read at open. No reading, no limit.
qint64 automaticBudget()
{
    QFile meminfo(QStringLiteral("/proc/meminfo"));
    if (meminfo.open(QIODevice::ReadOnly)) {
        for (const QByteArray &line : meminfo.readAll().split('\n')) {
            if (line.startsWith("MemAvailable:"))
                return line.mid(13).trimmed().split(' ').first().toLongLong() * 1024 * 6 / 10;
        }
    }
    return std::numeric_limits<qint64>::max();
}

QString encodingBase(const QString &name)
{
    return name.endsWith(QLatin1String("-BOM"), Qt::CaseInsensitive) ? name.chopped(4) : name;
}

// detectedEncoding's answer without its two whole-file passes in the common
// case. Strictly valid UTF-8 with no NUL byte cannot carry a UTF-16/32 BOM
// (FF and FE never occur in UTF-8) or be BOM-less UTF-16 (that needs NULs),
// and strict validity implies the detector's looser UTF-8 check passes, so
// the detector would say UTF-8. Anything else goes to the detector. *valid
// keeps the strict verdict for the load to reuse.
QString wholeFileEncoding(const QByteArray &data, Utf8Scan::Validation *valid)
{
    *valid = Utf8Scan::validate(data.constData(), data.size());
    if (valid->valid && !std::memchr(data.constData(), 0, size_t(data.size())))
        return data.startsWith(kUtf8Bom) ? QStringLiteral("UTF-8-BOM") : QStringLiteral("UTF-8");
    return detectedEncoding(data);
}

} // namespace

// Spec 3.5.1: pick a tier by size, read the whole file within the memory
// budget (else a 2 MiB Preview), detect and convert to UTF-8, pick the view
// kind, and build a new buffer. Editors re-attach on bufferReplaced.
// All or nothing: a load that fails leaves the text, format and flags as
// they were.
bool Document::load(const QString &filePath)
{
    if (filePath != m_filePath)
        m_forcedEncoding.clear();  // a Reopen with Encoding choice is per file
    QFile file;
    if (!openRegularFile(file, filePath))
        return false;
    const FormatState before = formatState();
    FileMode mode = file.size() > s_largeThreshold ? LargeFile
                  : file.size() > s_mediumThreshold ? MediumFile : SmallFile;
    ViewKind kind = ViewKind::Editable;
    QByteArray utf8 = readWholeFile(file, mode, &kind);
    if (kind == ViewKind::Preview)
        utf8 = readPreview(file);
    if ((kind == ViewKind::LongLineView || kind == ViewKind::Preview)
        && Utf8Scan::longestLine(utf8.constData(), utf8.size()) > kReflowWidth) {
        utf8 = Utf8Scan::reflow(utf8, kReflowWidth);
    }
    if (kind != ViewKind::Editable)
        mode = LargeFile;
    std::unique_ptr<TextBuffer> buffer = TextBuffer::fromUtf8(
        utf8, mode == SmallFile ? BufferOptions::Styled : BufferOptions::StylesNone);
    utf8 = QByteArray();
    if (s_failBuffer)
        buffer.reset();
    if (!buffer) {
        restoreFormatState(before);
        m_lastError = tr("There is not enough memory to open this file.");
        return false;
    }
    adoptLoaded(filePath, std::move(buffer), mode, kind);
    return true;
}

QString Document::notRegularFileError(const QString &filePath, mode_t mode)
{
    const QString name = QFileInfo(filePath).fileName();
    if (S_ISDIR(mode))
        return tr("'%1' is a folder, not a file.").arg(name);
    return tr("'%1' is not a regular file (a pipe, device or socket), so it cannot be opened as text.")
        .arg(name);
}

QString Document::notSavableError(const QString &filePath, mode_t mode)
{
    const QString name = QFileInfo(filePath).fileName();
    if (S_ISDIR(mode))
        return tr("'%1' is a folder, not a file, so it cannot be saved over.").arg(name);
    return tr("'%1' is not a regular file (a pipe, device or socket), so it cannot be saved over.")
        .arg(name);
}

// Opens path for reading only if it is a regular file, without blocking. A
// FIFO would block open(2) until a writer appears and a device would be read
// without end, so both are refused; so is a folder. stat() first gives a
// socket (which open(2) cannot open) the same message; fstat() on the opened
// descriptor closes the race with a file swapped in between. /proc files are
// regular files reporting size 0 and still open.
bool Document::openRegularFile(QFile &file, const QString &filePath)
{
    const QByteArray path = QFile::encodeName(filePath);
    struct stat st {};
    if (::stat(path.constData(), &st) == 0 && !S_ISREG(st.st_mode)) {
        m_lastError = notRegularFileError(filePath, st.st_mode);
        return false;
    }
    const int fd = ::open(path.constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        m_lastError = qt_error_string(errno);
        return false;
    }
    // Blocking reads again: O_NONBLOCK was only for open(2).
    const int flags = ::fstat(fd, &st) == 0 ? ::fcntl(fd, F_GETFL) : -1;
    if (flags < 0 || (S_ISREG(st.st_mode) && ::fcntl(fd, F_SETFL, flags & ~O_NONBLOCK) != 0)) {
        m_lastError = qt_error_string(errno);
        ::close(fd);
        return false;
    }
    if (!S_ISREG(st.st_mode)) {
        m_lastError = notRegularFileError(filePath, st.st_mode);
        ::close(fd);
        return false;
    }
    // QFile sets its own error string, not errno.
    if (!file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        m_lastError = file.errorString();
        ::close(fd);
        return false;
    }
    return true;
}

Document::FormatState Document::formatState() const
{
    return {m_encoding, m_lineEnding, m_mixedLineEndings, m_decodedLossily};
}

void Document::restoreFormatState(const FormatState &state)
{
    m_encoding = state.encoding;
    m_lineEnding = state.lineEnding;
    m_mixedLineEndings = state.mixedLineEndings;
    m_decodedLossily = state.decodedLossily;
}

// Returns the buffer text, or sets *kind to Preview when the file does not fit
// the budget or the int UTF-16 positions (R1-9) and returns nothing.
QByteArray Document::readWholeFile(QFile &file, FileMode mode, ViewKind *kind)
{
    const qint64 budget = s_memoryBudget >= 0 ? s_memoryBudget : automaticBudget();
    const auto fits = [&](const QString &encoding) {
        return double(file.size()) * peakFactor(mode, encoding) <= double(budget);
    };
    *kind = ViewKind::Preview;
    if (!fits(QStringLiteral("UTF-8")))
        return QByteArray();
    QByteArray data = file.readAll();
    Utf8Scan::Validation valid;
    m_encoding = m_forcedEncoding.isEmpty() ? wholeFileEncoding(data, &valid) : m_forcedEncoding;
    if (!fits(m_encoding))
        return QByteArray();
    qint64 utf16Length = 0;
    QByteArray utf8 = toBufferText(std::move(data), &utf16Length, valid);
    if (utf16Length > s_utf16Cap)
        return QByteArray();
    if (Utf8Scan::longestLine(utf8.constData(), utf8.size()) > s_longLineThreshold)
        *kind = ViewKind::LongLineView;
    else
        *kind = mode == LargeFile ? ViewKind::LargeView : ViewKind::Editable;
    return utf8;
}

// The first 2 MiB, detected on the first 8 KB as before, cut back to a
// character boundary of that encoding (R1-2) so the cut alone is never lossy.
QByteArray Document::readPreview(QFile &file)
{
    file.seek(0);
    QByteArray data = file.read(kPreviewBytes);
    m_encoding = m_forcedEncoding.isEmpty() ? detectedEncoding(data.left(kProbeBytes)) : m_forcedEncoding;
    if (file.size() > data.size()) {
        const QByteArray base = encodingBase(m_encoding).toLatin1();
        data.truncate(Utf8Scan::previewCut(data.constData(), data.size(), base));
    }
    qint64 utf16Length = 0;
    return toBufferText(std::move(data), &utf16Length);
}

// Spec 3.5.1 steps 3-4. Valid UTF-8 is used in place; anything else, including
// bytes that fail strict validation (B1, R1-2), is decoded and re-encoded. A
// decode that cannot reproduce the bytes sets m_decodedLossily, which
// adoptLoaded turns into read-only once the buffer exists.
QByteArray Document::toBufferText(QByteArray data, qint64 *utf16Length, Utf8Scan::Validation known)
{
    if (takeUtf8Bytes(data, utf16Length, known))
        return data;
    DecodeResult decoded = TextCodec::decode(data, m_encoding);
    data = QByteArray();
    m_decodedLossily = !decoded.lossless;
    const QString text = adoptLineEndings(decoded.text);
    decoded.text = QString();
    *utf16Length = text.size();
    return text.toUtf8();
}

// Spec 3.5.1 step 3, in order: strict validation, BOM skip, the T1.8 NUL check
// on the untouched bytes, then the in-place EOL pass. False sends the bytes to
// the decode path unchanged. A valid `known` is a strict verdict already taken
// on these exact bytes; an invalid one means "not taken", so it is redone.
bool Document::takeUtf8Bytes(QByteArray &data, qint64 *utf16Length, Utf8Scan::Validation known)
{
    const QString canonical = TextCodec::canonicalName(m_encoding);
    const bool bom = canonical == QLatin1String("UTF-8-BOM");
    if ((canonical != QLatin1String("UTF-8") && !bom) || (bom && !data.startsWith(kUtf8Bom)))
        return false;
    const Utf8Scan::Validation valid =
        known.valid ? known : Utf8Scan::validate(data.constData(), data.size());
    if (!valid.valid)
        return false;
    if (bom)
        data.remove(0, kUtf8Bom.size());
    *utf16Length = valid.utf16Length - (bom ? 1 : 0);
    m_decodedLossily = false;
    if (Utf8Scan::hasNulBesideLineBreak(data.constData(), data.size())) {
        m_lineEnding = defaultLineEnding();
        m_mixedLineEndings = false;
        m_decodedLossily = true;
        return true;
    }
    const Utf8Scan::EolCounts counts = Utf8Scan::normaliseEols(data);
    m_lineEnding = lineEndingFromCounts(counts.crlf, counts.lf, counts.cr, &m_mixedLineEndings);
    *utf16Length -= counts.crlf;
    return true;
}

// Load and reload are Clean (D1): the new buffer is at its save point, and the
// conversion and draft flags go with the old text. A file without write
// permission opens read-only (D12): its edits could never be saved. An
// unwritable directory alone does not count; D7 offers "Save directly" for it.
// The user's read-only lock (-ro, setReadOnly) survives a reload; without it
// the flag follows these rules alone, so a file that now decodes losslessly
// and is writable becomes editable again.
void Document::adoptLoaded(const QString &filePath, std::unique_ptr<TextBuffer> buffer,
                           FileMode mode, ViewKind kind)
{
    m_fileMode = mode;
    m_viewKind = kind;
    m_isMinified = kind == ViewKind::LongLineView;
    const bool otherCause = kind != ViewKind::Editable || m_decodedLossily || m_userReadOnly;
    const bool writeProtected = !QFileInfo(filePath).isWritable();
    applyReadOnly(otherCause || writeProtected);
    m_onlyWriteProtected = writeProtected && !otherCause;
    attachBuffer(std::move(buffer));
    m_filePath = filePath;
    m_formatDirty = m_draftDirty = false;
    m_reportedModified = false;
    emit bufferReplaced();
    emit filePathChanged(m_filePath);
    emit encodingChanged(m_encoding);
    emit lineEndingChanged(m_lineEnding);
    emit modifiedChanged(m_reportedModified);
    emit contentsChanged();
}

void Document::setMemoryBudgetForTest(qint64 bytes)
{
    s_memoryBudget = bytes;
}

void Document::setLongLineThresholdForTest(qint64 bytes)
{
    s_longLineThreshold = bytes < 0 ? LONG_LINE_THRESHOLD : bytes;
}

void Document::setUtf16CapForTest(qint64 units)
{
    s_utf16Cap = units < 0 ? std::numeric_limits<int>::max() : units;
}

void Document::setBufferFailureForTest(bool fail)
{
    s_failBuffer = fail;
}

bool Document::isFormatDirty() const
{
    return m_formatDirty;
}

bool Document::hadMixedLineEndings() const
{
    return m_mixedLineEndings;
}

bool Document::wasDecodedLossily() const
{
    return m_decodedLossily;
}

namespace {

bool isLineBreak(QChar c)
{
    return c == QLatin1Char('\r') || c == QLatin1Char('\n');
}

// CR NUL LF NUL is UTF-16 decoded as an 8-bit charset; real text does not put
// NUL beside a line break.
bool hasNulBesideLineBreak(const QString &text)
{
    for (qsizetype i = text.indexOf(QChar(0)); i >= 0; i = text.indexOf(QChar(0), i + 1)) {
        if ((i > 0 && isLineBreak(text.at(i - 1)))
            || (i + 1 < text.size() && isLineBreak(text.at(i + 1)))) {
            return true;
        }
    }
    return false;
}

} // namespace

// Records the file's line endings and normalises the text to LF (D9, D11).
// T1.8 safety net: text that looks like misdecoded UTF-16 is left untouched
// and opened read-only, because normalising its CR NUL LF NUL would double
// every line break on save. The UI offers Reopen with Encoding.
QString Document::adoptLineEndings(const QString &text)
{
    if (hasNulBesideLineBreak(text)) {
        m_lineEnding = defaultLineEnding();
        m_mixedLineEndings = false;
        m_decodedLossily = true;
        return text;
    }
    m_lineEnding = detectLineEnding(text, &m_mixedLineEndings);
    return normalizeLineEndings(text, Unix);
}

// Re-reads the file's original bytes with the chosen codec. It is a reload,
// not a conversion: unsaved edits are discarded (the UI asks first).
bool Document::reloadWithEncoding(const QString &name)
{
    const QString canonical = TextCodec::canonicalName(name);
    if (canonical.isEmpty() || m_filePath.isEmpty() || isPartialView())
        return false;
    // The choice stays for later reloads of this file (File > Reload, the
    // external-change reload), as Notepad++ keeps a buffer's encoding.
    const QString previous = m_forcedEncoding;
    m_forcedEncoding = canonical;
    const bool loaded = load(m_filePath);
    if (!loaded)
        m_forcedEncoding = previous;
    return loaded;
}

qint64 Document::s_mediumThreshold = Document::MEDIUM_FILE_THRESHOLD;
qint64 Document::s_largeThreshold = Document::LARGE_FILE_THRESHOLD;
qint64 Document::s_memoryBudget = -1;  // -1: 60 % of MemAvailable at each open
qint64 Document::s_longLineThreshold = Document::LONG_LINE_THRESHOLD;
qint64 Document::s_utf16Cap = std::numeric_limits<int>::max();
bool Document::s_failBuffer = false;

// Tests force Medium mode on small fixtures. Pass MEDIUM_FILE_THRESHOLD and
// LARGE_FILE_THRESHOLD to restore the production values.
void Document::setSizeThresholdsForTest(qint64 medium, qint64 large)
{
    s_mediumThreshold = medium;
    s_largeThreshold = large;
}

// The majority ending wins and *mixed records that more than one kind occurred,
// because saving normalises a mixed file to that majority. A file with no line
// break takes the configured default; 1.0.0 reported CRLF for every such file.
Document::LineEnding Document::detectLineEnding(const QString &text, bool *mixed)
{
    qint64 crlf = 0, lf = 0, cr = 0;

    for (qint64 i = 0; i < text.length(); ++i) {
        if (text[i] == '\r') {
            if (i + 1 < text.length() && text[i + 1] == '\n') {
                ++crlf;
                ++i;
            } else {
                ++cr;
            }
        } else if (text[i] == '\n') {
            ++lf;
        }
    }

    return lineEndingFromCounts(crlf, lf, cr, mixed);
}

// One rule for the QString and the byte path (D9: no break takes the default).
Document::LineEnding Document::lineEndingFromCounts(qint64 crlf, qint64 lf, qint64 cr, bool *mixed)
{
    *mixed = (crlf > 0) + (lf > 0) + (cr > 0) > 1;
    if (crlf + lf + cr == 0) return defaultLineEnding();
    if (crlf >= lf && crlf >= cr) return Windows;
    if (cr > lf) return ClassicMac;
    return Unix;
}

Document::LineEnding Document::defaultLineEnding()
{
    const QString setting = Settings::instance().defaultLineEnding();
    if (setting == QLatin1String("CRLF")) return Windows;
    if (setting == QLatin1String("CR")) return ClassicMac;
    return Unix;
}

QString Document::normalizeLineEndings(const QString &text, LineEnding target)
{
    QString result;
    result.reserve(text.size());

    QString ending;
    switch (target) {
    case Unix: ending = "\n"; break;
    case Windows: ending = "\r\n"; break;
    case ClassicMac: ending = "\r"; break;
    }

    for (qint64 i = 0; i < text.length(); ++i) {
        if (text[i] == '\r') {
            result.append(ending);
            if (i + 1 < text.length() && text[i + 1] == '\n') {
                ++i;
            }
        } else if (text[i] == '\n') {
            result.append(ending);
        } else {
            result.append(text[i]);
        }
    }

    return result;
}
