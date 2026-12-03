#ifndef DOCUMENT_H
#define DOCUMENT_H

#include <QObject>
#include <QString>
#include <QFileInfo>
#include <memory>
#include <sys/types.h>

#include "utf8scan.h"

class QFile;
class TextBuffer;
struct EncodeResult;

// Outcome of a save. Callers branch on this instead of a bool so that a refused
// save (partial view, read-only, unencodable text) is never mistaken for an I/O
// error, and so the modified flags are cleared only on Ok.
enum class SaveResult { Ok, PartialView, EncodeLossy, ReadOnly, IoError, UnknownEncoding };

// Atomic is the default. AllowDirect is passed only after the user confirms a
// non-atomic write: a direct write restores the original when it fails, but a
// crash in the middle of one can still leave the file mixed. Even under
// Atomic, a save writes in place without asking when a replace would change
// the file to others: it has hard links, another owner, a group the user is
// not in (a new file cannot get it), or its group, ACL or user.* xattrs could
// not be copied onto the temp file. lastSaveWasDirect() reports it.
enum class WriteMode { Atomic, AllowDirect };

// How much of the file the buffer holds (spec 3.5.2). Editable covers Small and
// Medium; the other three are LargeFile, read-only and partial views (D3).
// LargeView: the whole file. LongLineView: the whole file with lines over
// 4,096 bytes wrapped. Preview: the first 2 MiB.
enum class ViewKind { Editable, LargeView, LongLineView, Preview };

class Document : public QObject
{
    Q_OBJECT

public:
    enum LineEnding {
        Unix,       // LF (\n)
        Windows,    // CRLF (\r\n)
        ClassicMac  // CR (\r)
    };

    // Three file modes (spec 3.5.2):
    // 1. Small (<= 20 MiB): full features, styled buffer
    // 2. Medium (<= 50 MiB): editable, unstyled buffer, no lexer or folding
    // 3. Large (> 50 MiB, a line over LONG_LINE_THRESHOLD, or over the memory
    //    budget): a read-only view; viewKind() says which
    static constexpr qint64 MEDIUM_FILE_THRESHOLD = 20 * 1024 * 1024;     // 20MB
    static constexpr qint64 LARGE_FILE_THRESHOLD = 50 * 1024 * 1024;      // 50MB
    static constexpr qint64 READONLY_FILE_THRESHOLD = 100 * 1024 * 1024;  // same as large
    // L (spec 3.5.3): a longer line opens the file as a LongLineView. SB6's
    // sweep (Small tier, JSON lexer, keystroke at the end of the line): 64 KiB
    // already fails the 50 ms keystroke-to-paint limit (max 60-114 ms), and
    // about 16 KiB passes (max 16-20 ms); first paint is <= 500 ms up to 1 MiB.
    // Owner decision 2026-11-29: keep L = 1 MiB (long lines stay editable,
    // slower than 50 ms per key). Never above 1 MiB.
    static constexpr qint64 LONG_LINE_THRESHOLD = 1024 * 1024;

    enum FileMode { SmallFile, MediumFile, LargeFile };

    // What a failed save left on disk. Unchanged: never written, or reserved
    // and trimmed back. Restored: written part-way, then the original bytes
    // were written back. Damaged: the restore failed too.
    enum class DiskState { Unchanged, Restored, Damaged };
    FileMode fileMode() const { return m_fileMode; }
    bool isMinified() const { return m_isMinified; }

    explicit Document(QObject *parent = nullptr);
    ~Document() override;

    // File operations
    bool load(const QString &filePath);
    SaveResult save(WriteMode mode = WriteMode::Atomic);
    SaveResult saveAs(const QString &filePath, WriteMode mode = WriteMode::Atomic);
    QString lastError() const { return m_lastError; }
    // True after IoError only when the atomic temp file could not be created
    // and the target itself is writable: only then is "Save directly" safe.
    bool directWriteAvailable() const;
    // True when the last successful save wrote in place (hard link, foreign
    // owner, foreign group or a failed metadata copy; see WriteMode), because
    // an atomic replace would have broken the link or changed the metadata.
    bool lastSaveWasDirect() const;
    // Meaningful after a save that did not return Ok.
    DiskState lastSaveDiskState() const;
    // Where the original bytes were copied when a Damaged write could not be
    // undone; empty unless that copy was written.
    QString recoveryCopyPath() const;
    // Tests only: false skips the space reservation before a direct write, so
    // a failing write reaches the restore step.
    static void setReserveSpaceForTest(bool reserve);
    // I2 (spec 3.2): the text differs from the save point, a conversion is
    // pending, or a restored draft is shown. Text undo can reach the save point
    // but never clears the other two: only a successful save or load does.
    // Also true for a normal document marked missing on disk (spec 3.6).
    bool isModified() const;
    bool isFormatDirty() const;
    bool isUntitled() const { return m_filePath.isEmpty(); }

    // Folder pane Stage 2 (spec 2026-12-02-folder-pane-stage2, 3.4): the file
    // was renamed, or a folder above it was, so the same inode now has this
    // path. Only the path changes, as Save As changes it; the text, undo
    // history, modified state, encoding and cursor are untouched.
    void adoptMovedPath(const QString &newPath);
    // Spec 3.6 Keep, and a trash of a document with unsaved changes: the file
    // is gone from disk. The flag is set for every document (it deduplicates
    // the missing bar, and DocumentManager drops the watch) but makes only a
    // normal document modified, and so drafted: a partial view or a read-only
    // document is never cached (R1-4, R2-2). A successful save clears it.
    void markMissingOnDisk();
    bool isMissingOnDisk() const { return m_missingOnDisk; }

    // File info
    QString filePath() const { return m_filePath; }
    QString fileName() const;
    // The file name, or for an untitled document its untitled name ("Untitled
    // N", given by the window that created it). The name belongs to the
    // document, so every view of it (tab, prompts, menus, drafts) agrees and
    // it survives edits, undo and moves between views.
    QString displayName() const;
    QString untitledName() const { return m_untitledName; }
    void setUntitledName(const QString &name) { m_untitledName = name; }

    // Encoding
    QString encoding() const { return m_encoding; }
    void setEncoding(const QString &encoding);
    // Taken before a setEncoding whose save may not happen (Save as UTF-8);
    // restoring it brings back the encoding, a Reopen with Encoding choice
    // and the format-dirty flag as they were.
    struct EncodingChoice {
        QString encoding;
        QString forced;
        bool formatDirty = false;
    };
    EncodingChoice encodingChoice() const { return {m_encoding, m_forcedEncoding, m_formatDirty}; }
    void restoreEncodingChoice(const EncodingChoice &choice);
    // A new untitled document's encoding (Preferences > New Document): its
    // starting state, not a conversion, so it marks nothing modified. Ignored
    // once the document has a file or any change.
    void setInitialEncoding(const QString &encoding);
    LineEnding lineEnding() const { return m_lineEnding; }
    void setLineEnding(LineEnding ending);
    // Edit > EOL Conversion: one undo step, as in Notepad++. Undo and Redo
    // switch the ending back and forth, and the modified flag follows the
    // save point as for a text edit. setLineEnding (a restored draft) is
    // not undoable and stays a pending conversion.
    void convertLineEnding(LineEnding ending);
    QString lineEndingString() const;
    bool wasDecodedLossily() const;
    bool hadMixedLineEndings() const;
    bool reloadWithEncoding(const QString &name);

    // Content access. The buffer is the only copy of the text (spec 3.2); it is
    // replaced by every load (bufferReplaced), never by an edit.
    TextBuffer *buffer() const;
    QString text() const;
    bool isEmpty() const;
    void setText(const QString &text);
    // Copies text in without touching any modified flag or emitting a signal.
    // The editor->document bridge (Editor::syncToDocument) uses it so a copy is
    // never mistaken for an edit; setText is the edit path and sets modified.
    void replaceContent(const QString &text);
    // Puts back text the user had not saved (a cached draft). The text is the undo baseline, as in 1.0.2: undo cannot step back
    // to the text it replaced, and the document is modified until saved.
    void restoreUnsavedText(const QString &text);

    // Editing
    void insert(qint64 position, const QString &text);
    void remove(qint64 position, qint64 length);

    // Undo/Redo
    bool canUndo() const;
    bool canRedo() const;
    void undo();
    void redo();

    // Language
    QString language() const { return m_language; }
    void setLanguage(const QString &language);

    // Read-only mode. setReadOnly is the user's (or -ro's) choice: true locks
    // the document across reloads; false lifts the lock, and a reload then
    // applies only the automatic rules (unwritable file, lossy decode, partial
    // view).
    bool isReadOnly() const { return m_readOnly; }
    void setReadOnly(bool readOnly);

    // Large file support. A LargeFile-mode document is not the file on disk
    // byte for byte (a prefix, or wrapped lines) or is too large to edit, so
    // saving it is refused.
    bool isPartialView() const { return m_fileMode == LargeFile; }
    ViewKind viewKind() const;
    static void setSizeThresholdsForTest(qint64 medium, qint64 large);
    // Each takes -1 to restore the automatic value.
    static void setMemoryBudgetForTest(qint64 bytes);
    static void setLongLineThresholdForTest(qint64 bytes);
    static void setUtf16CapForTest(qint64 units);
    // Tests only: true makes every load fail as if its buffer could not be
    // allocated (TextBuffer::fromUtf8 returning null).
    static void setBufferFailureForTest(bool fail);

signals:
    void modifiedChanged(bool modified);
    void filePathChanged(const QString &path);
    void encodingChanged(const QString &encoding);
    void lineEndingChanged(LineEnding ending);
    void languageChanged(const QString &language);
    void readOnlyChanged(bool readOnly);
    void contentsChanged();
    void saved(const QString &path, const QByteArray &sha1, qint64 size);
    // A load built a new buffer. Views re-attach to buffer() in their slot.
    void bufferReplaced();
    // markMissingOnDisk set the flag; emitted once per transition.
    void missingOnDisk();

public slots:
    // false: the text becomes the save point and a restored draft is no longer
    // pending (SyncTarget::Clean). true: marks a restored draft (Modified).
    void setModified(bool modified);

private:
    std::unique_ptr<TextBuffer> m_buffer;
    QString m_filePath;
    QString m_untitledName;
    QString m_encoding = "UTF-8";
    LineEnding m_lineEnding = Unix;
    QString m_language;
    bool m_draftDirty = false;
    bool m_missingOnDisk = false;  // spec 3.6; see markMissingOnDisk
    bool m_reportedModified = false;  // what modifiedChanged last said
    int m_signalHold = 0;             // > 0 while an operation batches modifiedChanged
    bool m_readOnly = false;
    bool m_userReadOnly = false;  // the last setReadOnly; kept across reloads
    // Read-only only because the file has no write permission (D12, B4): Save
    // As to another path is allowed and re-checks it. Any setReadOnly clears it.
    bool m_onlyWriteProtected = false;
    FileMode m_fileMode = SmallFile;
    ViewKind m_viewKind = ViewKind::Editable;
    bool m_isMinified = false;
    QString m_lastError;
    bool m_directWriteAvailable = false;
    bool m_lastSaveWasDirect = false;
    bool m_formatDirty = false;
    bool m_mixedLineEndings = false;
    bool m_decodedLossily = false;  // also the decode's read-only verdict
    // The last Reopen with Encoding choice: every load() of the same file
    // decodes with it. Cleared by a load of another path or a conversion
    // (setEncoding). Not stored in the session.
    QString m_forcedEncoding;
    DiskState m_lastDiskState = DiskState::Unchanged;
    QString m_recoveryCopyPath;
    static qint64 s_mediumThreshold;
    static qint64 s_largeThreshold;
    static qint64 s_memoryBudget;
    static qint64 s_longLineThreshold;
    static qint64 s_utf16Cap;
    static bool s_failBuffer;
    static bool s_reserveSpace;

    friend class ModifiedSignalHold;
    // What a load decides before its buffer exists; put back when it fails.
    struct FormatState {
        QString encoding;
        LineEnding lineEnding;
        bool mixedLineEndings;
        bool decodedLossily;
    };
    FormatState formatState() const;
    void restoreFormatState(const FormatState &state);
    void applyReadOnly(bool readOnly);
    bool openRegularFile(QFile &file, const QString &filePath);
    static QString notRegularFileError(const QString &filePath, mode_t mode);
    static QString notSavableError(const QString &filePath, mode_t mode);
    void attachBuffer(std::unique_ptr<TextBuffer> buffer);
    void refreshModified();
    void onUndoMarker(qint64 token, bool undone);
    QByteArray readWholeFile(QFile &file, FileMode mode, ViewKind *kind);
    QByteArray readPreview(QFile &file);
    QByteArray toBufferText(QByteArray data, qint64 *utf16Length, Utf8Scan::Validation known = {});
    bool takeUtf8Bytes(QByteArray &data, qint64 *utf16Length, Utf8Scan::Validation known);
    void adoptLoaded(const QString &filePath, std::unique_ptr<TextBuffer> buffer, FileMode mode, ViewKind kind);
    QString adoptLineEndings(const QString &text);
    void setFormatDirty(bool dirty);
    SaveResult refusalFor(const QString &target) const;
    SaveResult writeBuffer(const QString &filePath, WriteMode mode, QByteArray *sha1, qint64 *size);
    EncodeResult encodeForSave();
    SaveResult writeAtomic(const QString &path, const QByteArray &data, WriteMode mode);
    SaveResult writeDirect(const QString &path, const QByteArray &data);
    bool reserveSpace(int fd, const QString &path, const QByteArray &original, qint64 size);
    void restoreOriginal(int fd, const QString &path, const QByteArray &original);
    void finishSave(const QString &path, const QByteArray &sha1, qint64 size);
    static LineEnding detectLineEnding(const QString &text, bool *mixed);
    static LineEnding lineEndingFromCounts(qint64 crlf, qint64 lf, qint64 cr, bool *mixed);
    static LineEnding defaultLineEnding();
    QString normalizeLineEndings(const QString &text, LineEnding target);
};

#endif // DOCUMENT_H
