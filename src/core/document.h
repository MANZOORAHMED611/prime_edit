#ifndef DOCUMENT_H
#define DOCUMENT_H

#include <QObject>
#include <QString>
#include <QFileInfo>
#include <QUuid>
#include <memory>
#include "piecetable.h"

class TextBuffer;

// Outcome of a save. Callers branch on this instead of a bool so that a refused
// save (partial view, read-only, unencodable text) is never mistaken for an I/O
// error, and so the modified flags are cleared only on Ok.
enum class SaveResult { Ok, PartialView, EncodeLossy, ReadOnly, IoError };

// Atomic is the default. AllowDirect is passed only after the user confirms a
// non-atomic write: a direct write restores the original when it fails, but a
// crash in the middle of one can still leave the file mixed.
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

    // Three file modes:
    // 1. Small (<20MB): full features — PieceTable, syntax highlighting, undo
    // 2. Medium (20-100MB): reduced — no PieceTable copy, no highlighting, limited undo
    // 3. Large/Extreme (>100MB OR single mega-line): viewer mode — chunked, read-only
    static constexpr qint64 MEDIUM_FILE_THRESHOLD = 20 * 1024 * 1024;     // 20MB
    static constexpr qint64 LARGE_FILE_THRESHOLD = 50 * 1024 * 1024;      // 50MB
    static constexpr qint64 READONLY_FILE_THRESHOLD = 100 * 1024 * 1024;  // same as large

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
    // True when the last successful save wrote in place (hard link or foreign
    // owner), because an atomic replace would have broken the link or owner.
    bool lastSaveWasDirect() const;
    // Meaningful after a save that did not return Ok.
    DiskState lastSaveDiskState() const;
    // Where the original bytes were copied when a Damaged write could not be
    // undone; empty unless that copy was written.
    QString recoveryCopyPath() const;
    // Tests only: false skips the space reservation before a direct write, so
    // a failing write reaches the restore step.
    static void setReserveSpaceForTest(bool reserve);
    // A pending encoding or line-ending conversion is a change too, and text
    // undo cannot reach it: only a successful save or load clears it.
    bool isModified() const { return m_modified || m_formatDirty; }
    bool isFormatDirty() const;
    bool isUntitled() const { return m_filePath.isEmpty(); }

    // File info
    QString filePath() const { return m_filePath; }
    QString fileName() const;
    QString displayName() const;

    // Encoding
    QString encoding() const { return m_encoding; }
    void setEncoding(const QString &encoding);
    LineEnding lineEnding() const { return m_lineEnding; }
    void setLineEnding(LineEnding ending);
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

    // Editing
    void insert(qint64 position, const QString &text);
    void remove(qint64 position, qint64 length);

    // Undo/Redo
    bool canUndo() const { return m_content.canUndo(); }
    bool canRedo() const { return m_content.canRedo(); }
    void undo();
    void redo();

    // Language
    QString language() const { return m_language; }
    void setLanguage(const QString &language);

    // Read-only mode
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

    // Recovery
    bool hasRecoveryFile() const;
    bool loadRecovery();
    void saveRecovery();
    void clearRecovery();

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

public slots:
    void setModified(bool modified);

private:
    PieceTable m_content;
    QString m_filePath;
    QString m_encoding = "UTF-8";
    LineEnding m_lineEnding = Unix;
    QString m_language;
    bool m_modified = false;
    bool m_readOnly = false;
    FileMode m_fileMode = SmallFile;
    bool m_isMinified = false;
    QString m_uuid;
    QString m_lastError;
    bool m_directWriteAvailable = false;
    bool m_lastSaveWasDirect = false;
    bool m_formatDirty = false;
    bool m_mixedLineEndings = false;
    bool m_decodedLossily = false;
    QString m_forcedEncoding;  // set only while reloadWithEncoding runs load()
    DiskState m_lastDiskState = DiskState::Unchanged;
    QString m_recoveryCopyPath;
    static qint64 s_mediumThreshold;
    static qint64 s_largeThreshold;
    static bool s_reserveSpace;

    QString decodeLoaded(const QByteArray &data);
    QString adoptLineEndings(const QString &text);
    void setFormatDirty(bool dirty);
    SaveResult refusalFor() const;
    SaveResult writeAtomic(const QString &path, const QByteArray &data, WriteMode mode);
    SaveResult writeDirect(const QString &path, const QByteArray &data);
    bool reserveSpace(int fd, const QString &path, const QByteArray &original, qint64 size);
    void restoreOriginal(int fd, const QString &path, const QByteArray &original);
    void finishSave(const QString &path, const QByteArray &sha1, qint64 size);
    static LineEnding detectLineEnding(const QString &text, bool *mixed);
    static LineEnding defaultLineEnding();
    QString normalizeLineEndings(const QString &text, LineEnding target);
    QString recoveryFilePath() const;
};

#endif // DOCUMENT_H
