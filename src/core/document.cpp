#include "document.h"
#include "charsetdetector.h"
#include "filemetadata.h"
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
#include <QUuid>
#include "textcodec.h"

#include "utf8scan.h"

#include <cerrno>
#include <cstring>
#include <limits>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {

const QByteArray kUtf8Bom("\xEF\xBB\xBF", 3);

} // namespace

Document::Document(QObject *parent)
    : QObject(parent)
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
    connect(m_buffer.get(), &TextBuffer::undoMarker, this, &Document::onUndoMarker);
}

void Document::refreshModified()
{
    if (m_signalHold > 0 || isModified() == m_reportedModified)
        return;
    m_reportedModified = isModified();
    emit modifiedChanged(m_reportedModified);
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

// Same file on disk: one inode, whatever the spelling, symlink or hard link.
// A target that does not exist yet can only match by its cleaned path.
bool isSameFile(const QString &a, const QString &b)
{
    struct stat sa {}, sb {};
    if (targetExists(a, &sa) && targetExists(b, &sb))
        return sa.st_dev == sb.st_dev && sa.st_ino == sb.st_ino;
    return QFileInfo(a).absoluteFilePath() == QFileInfo(b).absoluteFilePath();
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
// A document read-only only for lack of write permission may still be saved
// to another file (Notepad++ and 1.0.2 behaviour), never onto its own.
SaveResult Document::refusalFor(const QString &target) const
{
    if (isPartialView())
        return SaveResult::PartialView;
    if (m_readOnly && !(m_onlyWriteProtected && !isSameFile(target, m_filePath)))
        return SaveResult::ReadOnly;
    return SaveResult::Ok;
}

SaveResult Document::saveAs(const QString &filePath, WriteMode mode)
{
    m_directWriteAvailable = false;
    m_lastSaveWasDirect = false;
    m_lastDiskState = DiskState::Unchanged;
    m_recoveryCopyPath.clear();
    const SaveResult refusal = refusalFor(filePath);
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
    if (m_onlyWriteProtected && QFileInfo(m_filePath).isWritable())
        applyReadOnly(false);  // bound to a writable copy now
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
    if (encoded.converterFailed) {
        m_lastError = tr("PrimeEdit cannot write the encoding \"%1\". Choose another encoding "
                         "from the Encoding menu, then save again.").arg(m_encoding);
        return SaveResult::UnknownEncoding;
    }
    if (!encoded.unmappable.isEmpty()) {
        m_lastError = tr("%n character(s) cannot be encoded in %1.", nullptr,
                         int(encoded.unmappable.size())).arg(m_encoding);
        return SaveResult::EncodeLossy;
    }
    const QByteArray &data = encoded.bytes;

    struct stat st {};
    const bool exists = targetExists(filePath, &st);
    // A FIFO, device or socket would be replaced by a regular file (or block
    // the write); a symlink is followed, so one to a regular file still saves.
    if (exists && !S_ISREG(st.st_mode)) {
        m_lastError = notSavableError(filePath, st.st_mode);
        return SaveResult::IoError;
    }
    if (exists && !targetWritable(filePath)) {
        m_lastError = tr("File is read-only.");
        return SaveResult::IoError;
    }
    // An atomic replace would split a hard link, hand the file to us, or give
    // it our group; the user asked to save this file, so write it in place
    // instead. writeAtomic copies the group, ACL and xattrs onto the temp file.
    const bool direct = exists && (st.st_nlink > 1 || st.st_uid != ::geteuid()
                                   || !FileMetadata::canSetGroup(st.st_gid));
    const SaveResult result = direct ? writeDirect(filePath, data)
                                     : writeAtomic(filePath, data, mode);
    if (result != SaveResult::Ok)
        return result;

    m_lastSaveWasDirect = direct || m_lastSaveWasDirect;  // writeAtomic may fall back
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
        return TextCodec::encode(normalizeLineEndings(Utf8Scan::toQString(p, n), m_lineEnding), m_encoding);
    EncodeResult result;
    const QByteArray prefix = bom ? kUtf8Bom : QByteArray();
    if (m_lineEnding == Unix && !std::memchr(p, '\r', size_t(n)))
        result.bytes = bom ? prefix + QByteArray::fromRawData(p, n) : QByteArray::fromRawData(p, n);
    else
        result.bytes = Utf8Scan::convertEols(p, n, lineEndingString().toLatin1(), prefix);
    return result;
}

SaveResult Document::writeAtomic(const QString &path, const QByteArray &data, WriteMode mode)
{
    // Unbuffered: QSaveFile's 16 KiB buffer hides a failed write(2) and commits
    // the truncated temp file (spec P1.12). Qt's commit() calls fdatasync but
    // does not check the result (Qt 6.2.4, verified with an LD_PRELOAD shim),
    // so this helper syncs and checks itself before the rename: fsync, so the
    // copied group, ACL and xattrs are on disk with the data.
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
    // The replacement must keep what the rename would drop. When it cannot
    // (an xattr the filesystem refuses, a group chown denied by NFS), write in
    // place, which keeps the inode and so all of it.
    if (QFileInfo::exists(path) && !FileMetadata::copyOnto(path, file.handle())) {
        file.cancelWriting();
        m_lastSaveWasDirect = true;
        return writeDirect(path, data);
    }
    // Qt sets no error after a short write ("Unknown error"), so the message
    // comes from errno, captured before anything else can change it.
    errno = 0;
    if (file.write(data) != data.size() || ::fsync(file.handle()) != 0) {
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
    if (!FileUtils::ensurePrivateDir(dir) || !FileUtils::writeFileAtomic(copy, original))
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
    m_draftDirty = m_formatDirty = m_missingOnDisk = false;
    m_reportedModified = isModified();
    if (oldPath != m_filePath)
        emit filePathChanged(m_filePath);
    emit modifiedChanged(m_reportedModified);
    m_lastError.clear();
    // DocumentManager records this to recognise the watcher event the save causes.
    emit saved(m_filePath, sha1, size);
}

void Document::adoptMovedPath(const QString &newPath)
{
    if (newPath == m_filePath)
        return;
    m_filePath = newPath;
    emit filePathChanged(m_filePath);
}

void Document::markMissingOnDisk()
{
    if (m_missingOnDisk)
        return;
    m_missingOnDisk = true;
    emit missingOnDisk();
    refreshModified();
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
    return Utf8Scan::toQString(m_buffer->bufferPointer(), m_buffer->length());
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
    const bool missingCounts = m_missingOnDisk && !isPartialView() && !m_readOnly;
    return !m_buffer->isSavePoint() || m_formatDirty || m_draftDirty || missingCounts;
}

void Document::setReserveSpaceForTest(bool reserve)
{
    s_reserveSpace = reserve;
}

bool Document::s_reserveSpace = true;
