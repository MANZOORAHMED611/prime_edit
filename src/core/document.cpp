#include "document.h"
#include "charsetdetector.h"
#include "textbuffer.h"
#include "utils/fileutils.h"
#include "utils/settings.h"
#include <QApplication>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QStandardPaths>
#include <QCryptographicHash>
#include <QSaveFile>
#include "textcodec.h"

#include "utf8scan.h"

#include <cerrno>
#include <cstring>
#include <limits>
#include <fcntl.h>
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

Document::Document(QObject *parent)
    : QObject(parent)
    , m_uuid(QUuid::createUuid().toString(QUuid::Id128))
{
    std::unique_ptr<TextBuffer> empty = TextBuffer::fromUtf8(QByteArray(), BufferOptions::Styled);
    Q_CHECK_PTR(empty);
    attachBuffer(std::move(empty));
}

Document::~Document()
{
}

void Document::attachBuffer(std::unique_ptr<TextBuffer> buffer)
{
    m_buffer = std::move(buffer);
    m_buffer->setReadOnly(m_readOnly);
    connect(m_buffer.get(), &TextBuffer::savePointChanged, this, &Document::refreshModified);
}

void Document::refreshModified()
{
    if (m_signalHold > 0 || isModified() == m_reportedModified)
        return;
    m_reportedModified = isModified();
    emit modifiedChanged(m_reportedModified);
}

// Spec 3.5.1: pick a tier by size, read the whole file within the memory
// budget (else a 2 MiB Preview), detect and convert to UTF-8, pick the view
// kind, and build a new buffer. Editors re-attach on bufferReplaced.
bool Document::load(const QString &filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly))
        return false;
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
    if (!buffer) {
        m_lastError = tr("There is not enough memory to open this file.");
        return false;
    }
    adoptLoaded(filePath, std::move(buffer), mode, kind);
    return true;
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
    m_encoding = m_forcedEncoding.isEmpty() ? detectedEncoding(data) : m_forcedEncoding;
    if (!fits(m_encoding))
        return QByteArray();
    qint64 utf16Length = 0;
    QByteArray utf8 = toBufferText(std::move(data), &utf16Length);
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
// decode that cannot reproduce the bytes opens the document read-only.
QByteArray Document::toBufferText(QByteArray data, qint64 *utf16Length)
{
    if (takeUtf8Bytes(data, utf16Length))
        return data;
    DecodeResult decoded = TextCodec::decode(data, m_encoding);
    data = QByteArray();
    m_decodedLossily = !decoded.lossless;
    setReadOnly(m_decodedLossily);
    const QString text = adoptLineEndings(decoded.text);
    decoded.text = QString();
    *utf16Length = text.size();
    return text.toUtf8();
}

// Spec 3.5.1 step 3, in order: strict validation, BOM skip, the T1.8 NUL check
// on the untouched bytes, then the in-place EOL pass. False sends the bytes to
// the decode path unchanged.
bool Document::takeUtf8Bytes(QByteArray &data, qint64 *utf16Length)
{
    const QString canonical = TextCodec::canonicalName(m_encoding);
    const bool bom = canonical == QLatin1String("UTF-8-BOM");
    if ((canonical != QLatin1String("UTF-8") && !bom) || (bom && !data.startsWith(kUtf8Bom)))
        return false;
    const Utf8Scan::Validation valid = Utf8Scan::validate(data.constData(), data.size());
    if (!valid.valid)
        return false;
    if (bom)
        data.remove(0, kUtf8Bom.size());
    *utf16Length = valid.utf16Length - (bom ? 1 : 0);
    m_decodedLossily = false;
    setReadOnly(false);
    if (Utf8Scan::hasNulBesideLineBreak(data.constData(), data.size())) {
        m_lineEnding = defaultLineEnding();
        m_mixedLineEndings = false;
        m_decodedLossily = true;
        setReadOnly(true);
        return true;
    }
    const Utf8Scan::EolCounts counts = Utf8Scan::normaliseEols(data);
    m_lineEnding = lineEndingFromCounts(counts.crlf, counts.lf, counts.cr, &m_mixedLineEndings);
    *utf16Length -= counts.crlf;
    return true;
}

// Load and reload are Clean (D1): the new buffer is at its save point, and the
// conversion and draft flags go with the old text.
void Document::adoptLoaded(const QString &filePath, std::unique_ptr<TextBuffer> buffer,
                           FileMode mode, ViewKind kind)
{
    m_fileMode = mode;
    m_viewKind = kind;
    m_isMinified = kind == ViewKind::LongLineView;
    if (kind != ViewKind::Editable)
        setReadOnly(true);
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

namespace {

// stat() follows symlinks, so these describe the file a save actually replaces.
bool targetExists(const QString &path, struct stat *st)
{
    return ::stat(QFile::encodeName(path).constData(), st) == 0;
}

bool targetWritable(const QString &path)
{
    return ::access(QFile::encodeName(path).constData(), W_OK) == 0;
}

// Writes all of data from offset 0, looping on short writes. On false, errno
// says why.
bool writeAllFromStart(int fd, const QByteArray &data)
{
    qint64 done = 0;
    while (done < data.size()) {
        const ssize_t n = ::pwrite(fd, data.constData() + done,
                                   static_cast<size_t>(data.size() - done), static_cast<off_t>(done));
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0) {
            if (n == 0)
                errno = EIO;
            return false;
        }
        done += n;
    }
    return true;
}

// The file holds exactly data, on disk.
bool overwriteWith(int fd, const QByteArray &data)
{
    return writeAllFromStart(fd, data) && ::ftruncate(fd, static_cast<off_t>(data.size())) == 0
        && ::fsync(fd) == 0;
}

// Closes a POSIX descriptor on scope exit.
struct FdCloser {
    int fd;
    ~FdCloser() { ::close(fd); }
};

} // namespace

SaveResult Document::save(WriteMode mode)
{
    if (m_filePath.isEmpty()) {
        m_lastError = tr("The document has no file name.");
        return SaveResult::IoError;
    }
    return saveAs(m_filePath, mode);
}

// A partial view holds only part of the file and a read-only document was
// opened from bytes it cannot reproduce; writing either would destroy data.
SaveResult Document::refusalFor() const
{
    if (isPartialView())
        return SaveResult::PartialView;
    if (m_readOnly)
        return SaveResult::ReadOnly;
    return SaveResult::Ok;
}

SaveResult Document::saveAs(const QString &filePath, WriteMode mode)
{
    m_directWriteAvailable = false;
    m_lastSaveWasDirect = false;
    m_lastDiskState = DiskState::Unchanged;
    m_recoveryCopyPath.clear();
    const SaveResult refusal = refusalFor();
    if (refusal != SaveResult::Ok) {
        m_lastError = refusal == SaveResult::PartialView
            ? tr("Only part of this file is loaded, so it cannot be saved.")
            : tr("The document is read-only.");
        return refusal;
    }
    QByteArray sha1;
    qint64 size = 0;
    const SaveResult result = writeBuffer(filePath, mode, &sha1, &size);
    if (result != SaveResult::Ok)
        return result;
    finishSave(filePath, sha1, size);
    return SaveResult::Ok;
}

// B2 (spec 3.3, R1-1): the bytes may be a view over the buffer. It lives only
// inside this function: writeAtomic and writeDirect emit nothing and open no
// dialog, the hash and size are taken while it is valid, and it is dropped on
// return, before finishSave emits any signal a slot could edit in.
SaveResult Document::writeBuffer(const QString &filePath, WriteMode mode, QByteArray *sha1, qint64 *size)
{
    [[maybe_unused]] const quint64 changesBefore = m_buffer->changeCount();
    const EncodeResult encoded = encodeForSave();
    if (!encoded.unmappable.isEmpty()) {
        m_lastError = tr("%n character(s) cannot be encoded in %1.", nullptr,
                         int(encoded.unmappable.size())).arg(m_encoding);
        return SaveResult::EncodeLossy;
    }
    const QByteArray &data = encoded.bytes;

    struct stat st {};
    const bool exists = targetExists(filePath, &st);
    if (exists && !targetWritable(filePath)) {
        m_lastError = tr("File is read-only.");
        return SaveResult::IoError;
    }
    // An atomic replace would split a hard link or hand the file to us; the
    // user asked to save this file, so write it in place instead.
    const bool direct = exists && (st.st_nlink > 1 || st.st_uid != ::geteuid());
    const SaveResult result = direct ? writeDirect(filePath, data)
                                     : writeAtomic(filePath, data, mode);
    if (result != SaveResult::Ok)
        return result;

    m_lastSaveWasDirect = direct;
    *sha1 = QCryptographicHash::hash(data, QCryptographicHash::Sha1);
    *size = data.size();
    Q_ASSERT_X(m_buffer->changeCount() == changesBefore, "Document::saveAs",
               "the buffer changed while its zero-copy view was live (B2)");
    return SaveResult::Ok;
}

// Spec 3.4 steps 1-4. UTF-8 with LF and no CR anywhere (B3: checked, not
// assumed) is the buffer itself, no copy. Other UTF-8 shapes take one byte
// pass; every other encoding goes through today's normalise-and-encode, so
// unmappable characters still refuse the write (I3).
EncodeResult Document::encodeForSave()
{
    const char *p = m_buffer->bufferPointer();
    const qint64 n = m_buffer->length();
    Q_ASSERT_X(Utf8Scan::validate(p, n).valid, "Document::saveAs", "the buffer is not valid UTF-8 (B1)");
    const QString canonical = TextCodec::canonicalName(m_encoding);
    const bool bom = canonical == QLatin1String("UTF-8-BOM");
    if (canonical != QLatin1String("UTF-8") && !bom)
        return TextCodec::encode(normalizeLineEndings(QString::fromUtf8(p, n), m_lineEnding), m_encoding);
    EncodeResult result;
    const QByteArray prefix = bom ? kUtf8Bom : QByteArray();
    if (m_lineEnding == Unix && !std::memchr(p, '\r', size_t(n)))
        result.bytes = bom ? prefix + QByteArray(p, n) : QByteArray::fromRawData(p, n);
    else
        result.bytes = prefix + Utf8Scan::convertEols(p, n, lineEndingString().toLatin1());
    return result;
}

SaveResult Document::writeAtomic(const QString &path, const QByteArray &data, WriteMode mode)
{
    // Unbuffered: QSaveFile's 16 KiB buffer hides a failed write(2) and commits
    // the truncated temp file (spec P1.12). Qt's commit() calls fdatasync but
    // does not check the result (Qt 6.2.4, verified with an LD_PRELOAD shim),
    // so this helper syncs and checks itself before the rename.
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Unbuffered)) {
        m_lastError = file.errorString();
        const bool exists = QFileInfo::exists(path);
        // Only after the user confirmed, and through writeDirect, which never
        // truncates before the new bytes are written (spec P1.11 F1).
        if (exists && mode == WriteMode::AllowDirect)
            return writeDirect(path, data);
        // Offered only when the directory refused the temp file and the target
        // (already checked writable) exists.
        const QString dir = QFileInfo(path).absolutePath();
        m_directWriteAvailable = exists && !targetWritable(dir);
        return SaveResult::IoError;
    }
    // Qt sets no error after a short write ("Unknown error"), so the message
    // comes from errno, captured before anything else can change it.
    errno = 0;
    if (file.write(data) != data.size() || ::fdatasync(file.handle()) != 0) {
        const int error = errno;
        m_lastError = error != 0 ? qt_error_string(error) : file.errorString();
        file.cancelWriting();
        return SaveResult::IoError;
    }
    if (!file.commit()) {
        m_lastError = file.errorString();
        file.cancelWriting();
        return SaveResult::IoError;
    }
    return SaveResult::Ok;
}

// In-place write (spec P1.11 §3.1): reserve the space, overwrite from offset
// 0, trim, fsync. Nothing truncates the file before the new bytes are on disk,
// and a failed write puts the original bytes back.
SaveResult Document::writeDirect(const QString &path, const QByteArray &data)
{
    QFile in(path);
    if (!in.open(QIODevice::ReadOnly)) {
        m_lastError = in.errorString();
        return SaveResult::IoError;
    }
    const QByteArray original = in.readAll();
    if (in.error() != QFileDevice::NoError) {
        m_lastError = in.errorString();
        return SaveResult::IoError;
    }
    in.close();
    const int fd = ::open(QFile::encodeName(path).constData(), O_WRONLY | O_CLOEXEC);
    if (fd < 0) {
        m_lastError = qt_error_string(errno);
        return SaveResult::IoError;
    }
    const FdCloser closer{fd};
    if (data.size() > original.size() && !reserveSpace(fd, path, original, data.size()))
        return SaveResult::IoError;
    if (overwriteWith(fd, data))
        return SaveResult::Ok;
    m_lastError = qt_error_string(errno);
    restoreOriginal(fd, path, original);
    return SaveResult::IoError;
}

// The fallocate syscall, never posix_fallocate: glibc emulates that on
// filesystems without fallocate by writing a NUL per block past EOF, which
// could leave the file padded. EOPNOTSUPP continues unreserved; the restore
// step still protects the original. Returns false when the save must stop.
bool Document::reserveSpace(int fd, const QString &path, const QByteArray &original, qint64 size)
{
    if (!s_reserveSpace || ::fallocate(fd, 0, 0, static_cast<off_t>(size)) == 0
        || errno == EOPNOTSUPP) {
        return true;
    }
    m_lastError = qt_error_string(errno);
    // A failed fallocate can leave part of the range allocated and the size grown.
    struct stat st {};
    if (::ftruncate(fd, static_cast<off_t>(original.size())) == 0 && ::fstat(fd, &st) == 0
        && st.st_size == original.size()) {
        return false;
    }
    restoreOriginal(fd, path, original);
    return false;
}

// The original's blocks are still allocated, so writing it back needs no new
// space on a non-CoW filesystem. If even that fails, keep a copy beside the
// draft cache so the old contents are not lost with the file.
void Document::restoreOriginal(int fd, const QString &path, const QByteArray &original)
{
    if (overwriteWith(fd, original)) {
        m_lastDiskState = DiskState::Restored;
        return;
    }
    m_lastDiskState = DiskState::Damaged;
    const QString dir = FileUtils::unsavedCacheBase() + QStringLiteral(".recovered");
    const QString copy = dir + QLatin1Char('/') + QFileInfo(path).fileName() + QLatin1Char('.')
        + QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (!QDir().mkpath(dir) || !FileUtils::writeFileAtomic(copy, original))
        return;
    // writeFileAtomic reports a failed write or sync (spec P1.12); the size
    // check stays as a cheap second proof before telling the user the old
    // contents are safe there.
    if (QFileInfo(copy).size() == original.size())
        m_recoveryCopyPath = copy;
    else
        QFile::remove(copy);
}

void Document::finishSave(const QString &path, const QByteArray &sha1, qint64 size)
{
    // R2-2: every flag is clean before the first signal, so a slot that edits
    // during these signals leaves the document modified.
    const QString oldPath = m_filePath;
    m_filePath = path;
    ++m_signalHold;
    m_buffer->setSavePoint();
    --m_signalHold;
    m_draftDirty = m_formatDirty = false;
    m_reportedModified = isModified();
    if (oldPath != m_filePath)
        emit filePathChanged(m_filePath);
    emit modifiedChanged(m_reportedModified);
    clearRecovery();
    m_lastError.clear();
    // DocumentManager records this to recognise the watcher event the save causes.
    emit saved(m_filePath, sha1, size);
}

bool Document::directWriteAvailable() const
{
    return m_directWriteAvailable;
}

bool Document::lastSaveWasDirect() const
{
    return m_lastSaveWasDirect;
}

Document::DiskState Document::lastSaveDiskState() const
{
    return m_lastDiskState;
}

QString Document::recoveryCopyPath() const
{
    return m_recoveryCopyPath;
}

TextBuffer *Document::buffer() const
{
    return m_buffer.get();
}

QString Document::text() const
{
    return QString::fromUtf8(m_buffer->bufferPointer(), m_buffer->length());
}

bool Document::isEmpty() const
{
    return m_buffer->length() == 0;
}

ViewKind Document::viewKind() const
{
    return m_viewKind;
}

bool Document::isModified() const
{
    return !m_buffer->isSavePoint() || m_formatDirty || m_draftDirty;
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

void Document::setReserveSpaceForTest(bool reserve)
{
    s_reserveSpace = reserve;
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
        setReadOnly(true);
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
    m_forcedEncoding = canonical;
    const bool loaded = load(m_filePath);
    m_forcedEncoding.clear();
    return loaded;
}

qint64 Document::s_mediumThreshold = Document::MEDIUM_FILE_THRESHOLD;
qint64 Document::s_largeThreshold = Document::LARGE_FILE_THRESHOLD;
qint64 Document::s_memoryBudget = -1;  // -1: 60 % of MemAvailable at each open
qint64 Document::s_longLineThreshold = Document::LONG_LINE_THRESHOLD;
qint64 Document::s_utf16Cap = std::numeric_limits<int>::max();
bool Document::s_reserveSpace = true;

// Tests force Medium mode on small fixtures. Pass MEDIUM_FILE_THRESHOLD and
// LARGE_FILE_THRESHOLD to restore the production values.
void Document::setSizeThresholdsForTest(qint64 medium, qint64 large)
{
    s_mediumThreshold = medium;
    s_largeThreshold = large;
}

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
        return tr("Untitled");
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
        setFormatDirty(true);
        emit encodingChanged(m_encoding);
    }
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
    m_buffer->setReadOnly(readOnly);
    if (m_readOnly != readOnly) {
        m_readOnly = readOnly;
        emit readOnlyChanged(m_readOnly);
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

void Document::setFormatDirty(bool dirty)
{
    m_formatDirty = dirty;
    refreshModified();
}

bool Document::hasRecoveryFile() const
{
    return QFile::exists(recoveryFilePath());
}

bool Document::loadRecovery()
{
    QString recoveryPath = recoveryFilePath();
    if (!QFile::exists(recoveryPath)) {
        return false;
    }

    QFile file(recoveryPath);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }

    QString text = QString::fromUtf8(file.readAll());
    file.close();

    setText(text);
    setModified(true);

    return true;
}

void Document::saveRecovery()
{
    QString recoveryPath = recoveryFilePath();
    QDir().mkpath(QFileInfo(recoveryPath).absolutePath());

    QFile file(recoveryPath);
    if (!file.open(QIODevice::WriteOnly)) {
        return;
    }

    file.write(m_buffer->bufferPointer(), m_buffer->length());
    file.close();
}

void Document::clearRecovery()
{
    QString recoveryPath = recoveryFilePath();
    if (QFile::exists(recoveryPath)) {
        QFile::remove(recoveryPath);
    }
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

QString Document::recoveryFilePath() const
{
    QString dataPath = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QString hash;

    if (m_filePath.isEmpty()) {
        hash = m_uuid;
    } else {
        hash = QString::fromLatin1(
            QCryptographicHash::hash(m_filePath.toUtf8(), QCryptographicHash::Md5).toHex());
    }

    return dataPath + "/recovery/" + hash + ".recovery";
}
