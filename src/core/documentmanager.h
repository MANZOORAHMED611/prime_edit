#ifndef DOCUMENTMANAGER_H
#define DOCUMENTMANAGER_H

#include <QObject>
#include <QList>
#include <QFileSystemWatcher>
#include <QDateTime>
#include <QHash>
#include <QPointer>
#include <QSet>
#include "document.h"
#include "openoptions.h"

class DocumentManager : public QObject
{
    Q_OBJECT

public:
    static DocumentManager &instance();

    Document *createDocument();
    // An already open document is returned as it is and never recorded.
    Document *openDocument(const QString &filePath,
                           RecentFilesPolicy recent = RecentFilesPolicy::Record);
    // Why the last openDocument returned nullptr (Document::lastError).
    QString lastOpenError() const { return m_lastOpenError; }
    bool closeDocument(Document *document, bool force = false);
    void closeAllDocuments();

    Document *findDocument(const QString &filePath) const;
    QList<Document*> documents() const { return m_documents; }

    // Folder pane Stage 2 (spec 2026-12-02-folder-pane-stage2, 3.4). An open
    // document whose file is an item, or lies below it, and its path below the
    // item in the document's own spelling (empty for the item itself).
    struct DocumentUnder {
        QPointer<Document> document;
        QString suffix;
    };
    // Collected before a rename or trash, by identity (R2-1): the item's
    // (st_dev, st_ino) from lstat matches when lstat or stat of any prefix of
    // the document's spelled path, the file included, equals it; the suffix
    // follows the first match. Untitled documents, documents marked missing
    // and documents whose file does not exist are skipped.
    QList<DocumentUnder> documentsUnder(const QString &itemPath) const;
    // Gate round 1 (G-1): after a successful rename or trash, the collected
    // documents that are still open and whose own spelled path no longer
    // exists (lstat fails). Identity also collects other hard links and
    // bind-mount spellings of the item; their paths still exist, so they are
    // left out and must be left completely untouched (no retarget, no close,
    // no missing mark). S2's trash tab rule acts only on this list.
    QList<DocumentUnder> displacedDocuments(const QList<DocumentUnder> &collected) const;
    // After a successful rename to newItemPath: each displaced document (see
    // displacedDocuments, applied here) takes newItemPath + its suffix
    // (Document::adoptMovedPath), and its watch, own-save record and
    // recent-files entry (in place) follow.
    void retargetDocuments(const QList<DocumentUnder> &documents, const QString &newItemPath);
    // Spec 3.6, the focus and tab-activation route (R1-3): when the document's
    // file is gone, rechecks after kMissingRecheckMs and emits fileMissing if
    // it is still gone. A path found back does nothing (R2-2). Untitled,
    // closed and already missing documents are ignored.
    void checkMissing(Document *document);
    static constexpr int kMissingRecheckMs = 250;
    // The paths the file watcher holds now.
    QStringList watchedFiles() const { return m_fileWatcher->files(); }

    // Recent files
    QStringList recentFiles() const { return m_recentFiles; }
    void addRecentFile(const QString &filePath);
    void clearRecentFiles();

signals:
    void documentCreated(Document *document);
    void documentOpened(Document *document);
    void documentClosed(Document *document);
    void documentModifiedChanged(Document *document);
    void recentFilesChanged();
    // A document was written to path (Save, or Save As to a new path).
    void documentSaved(const QString &path);
    void fileExternallyModified(const QString &filePath);
    // An open document's file is still gone 250 ms after it was found
    // missing (spec 3.6). Never emitted for a document marked missing.
    void fileMissing(const QString &filePath);

private:
    explicit DocumentManager(QObject *parent = nullptr);
    ~DocumentManager() override;

    QList<Document*> m_documents;
    QStringList m_recentFiles;
    QFileSystemWatcher *m_fileWatcher;
    int m_untitledCount = 0;
    QString m_lastOpenError;

    // What our own last save wrote to each path. A watcher event whose current
    // file still matches is the echo of that save, not an external change.
    struct SaveRecord {
        QDateTime mtime;
        qint64 size = 0;
        QByteArray sha1;
    };
    QHash<QString, SaveRecord> m_ownSaves;
    // Paths waiting for the 250 ms missing recheck; true when a watcher event
    // asked, so a path found back goes on to the change flow.
    QHash<QString, bool> m_missingRechecks;
    // Documents whose watch was dropped because they went missing; their
    // next save watches the path afresh (R1-5).
    QSet<Document *> m_unwatchedMissing;

    void trackDocument(Document *doc);
    bool matchesOwnSave(const QString &path) const;
    void reportChange(const QString &path);
    void scheduleMissingRecheck(const QString &path, bool fromWatcher);
    void recheckMissing(const QString &path);
    bool replaceRecentFile(const QString &oldPath, const QString &newPath);

    static const int MAX_RECENT_FILES = 20;

private slots:
    void onDocumentModifiedChanged(bool modified);
    void onFileChanged(const QString &path);
    void onDocumentSaved(const QString &path, const QByteArray &sha1, qint64 size);
    void onDocumentMissing();
};

#endif // DOCUMENTMANAGER_H
