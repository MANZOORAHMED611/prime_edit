#include "documentmanager.h"
#include "utils/settings.h"
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QCryptographicHash>
#include <QTimer>

#include <sys/stat.h>

namespace {

bool sameIdentity(const QString &path, const struct stat &item)
{
    const QByteArray p = QFile::encodeName(path);
    struct stat st {};
    if (::lstat(p.constData(), &st) == 0 && st.st_dev == item.st_dev && st.st_ino == item.st_ino)
        return true;
    return ::stat(p.constData(), &st) == 0 && st.st_dev == item.st_dev && st.st_ino == item.st_ino;
}

// R2-1: the first prefix of the spelled path (shortest first, the whole path
// last) whose lstat or stat is the item gives the suffix after it.
bool suffixBelow(const QString &path, const struct stat &item, QString *suffix)
{
    const QString spelled = QDir::isAbsolutePath(path) ? path : QDir::current().absoluteFilePath(path);
    for (int end = spelled.indexOf(QLatin1Char('/'), 1);; end = spelled.indexOf(QLatin1Char('/'), end + 1)) {
        const QString prefix = end < 0 ? spelled : spelled.left(end);
        if (sameIdentity(prefix, item)) {
            *suffix = end < 0 ? QString() : spelled.mid(end + 1);
            return true;
        }
        if (end < 0)
            return false;
    }
}

} // namespace

DocumentManager &DocumentManager::instance()
{
    static DocumentManager instance;
    return instance;
}

DocumentManager::DocumentManager(QObject *parent)
    : QObject(parent)
{
    m_fileWatcher = new QFileSystemWatcher(this);
    connect(m_fileWatcher, &QFileSystemWatcher::fileChanged,
            this, &DocumentManager::onFileChanged);

    // Load recent files from settings
    m_recentFiles = Settings::instance().recentFiles();
}

DocumentManager::~DocumentManager()
{
    // Save recent files
    Settings::instance().setRecentFiles(m_recentFiles);
}

Document *DocumentManager::createDocument()
{
    Document *doc = new Document(this);
    m_documents.append(doc);
    trackDocument(doc);

    emit documentCreated(doc);
    return doc;
}

Document *DocumentManager::openDocument(const QString &filePath, RecentFilesPolicy recent)
{
    // Check if already open
    Document *existing = findDocument(filePath);
    if (existing) {
        return existing;
    }

    Document *doc = new Document(this);
    if (!doc->load(filePath)) {
        m_lastOpenError = doc->lastError();
        delete doc;
        return nullptr;
    }

    m_documents.append(doc);
    if (recent == RecentFilesPolicy::Record)
        addRecentFile(filePath);
    m_fileWatcher->addPath(filePath);
    trackDocument(doc);

    emit documentOpened(doc);
    return doc;
}

bool DocumentManager::closeDocument(Document *document, bool force)
{
    if (!m_documents.contains(document)) {
        return false;
    }

    if (!force && document->isModified()) {
        return false;  // Caller should handle prompting
    }

    if (!document->filePath().isEmpty()) {
        m_fileWatcher->removePath(document->filePath());
        m_ownSaves.remove(document->filePath());
    }
    m_unwatchedMissing.remove(document);
    m_documents.removeOne(document);
    emit documentClosed(document);
    document->deleteLater();

    return true;
}

void DocumentManager::closeAllDocuments()
{
    while (!m_documents.isEmpty()) {
        closeDocument(m_documents.first(), true);
    }
}

Document *DocumentManager::findDocument(const QString &filePath) const
{
    for (Document *doc : m_documents) {
        if (doc->filePath() == filePath) {
            return doc;
        }
    }
    return nullptr;
}

void DocumentManager::addRecentFile(const QString &filePath)
{
    m_recentFiles.removeAll(filePath);
    m_recentFiles.prepend(filePath);

    while (m_recentFiles.size() > MAX_RECENT_FILES) {
        m_recentFiles.removeLast();
    }

    Settings::instance().setRecentFiles(m_recentFiles);
    emit recentFilesChanged();
}

void DocumentManager::clearRecentFiles()
{
    m_recentFiles.clear();
    Settings::instance().setRecentFiles(m_recentFiles);
    emit recentFilesChanged();
}

void DocumentManager::onDocumentModifiedChanged(bool modified)
{
    Document *doc = qobject_cast<Document*>(sender());
    if (doc) {
        emit documentModifiedChanged(doc);
    }
}

void DocumentManager::trackDocument(Document *doc)
{
    connect(doc, &Document::modifiedChanged, this, &DocumentManager::onDocumentModifiedChanged);
    connect(doc, &Document::saved, this, &DocumentManager::onDocumentSaved);
    connect(doc, &Document::missingOnDisk, this, &DocumentManager::onDocumentMissing);
}

// R1-5: a missing document keeps no watch, so nothing about a later file of
// that name is reported until the document is saved back.
void DocumentManager::onDocumentMissing()
{
    Document *doc = qobject_cast<Document *>(sender());
    if (!doc || doc->isUntitled())
        return;
    m_fileWatcher->removePath(doc->filePath());
    m_unwatchedMissing.insert(doc);
}

// Records what the save wrote, and watches the path: after Save As the
// document lives at a path the watcher has not seen yet.
void DocumentManager::onDocumentSaved(const QString &path, const QByteArray &sha1, qint64 size)
{
    m_ownSaves.insert(path, SaveRecord{QFileInfo(path).lastModified(), size, sha1});
    // A missing document saved back (spec 3.6): watch the inode just written.
    Document *doc = qobject_cast<Document *>(sender());
    if (doc && m_unwatchedMissing.remove(doc))
        m_fileWatcher->removePath(path);
    if (!m_fileWatcher->files().contains(path)) {
        m_fileWatcher->addPath(path);
    }
    emit documentSaved(path);
}

// Cheap checks first; the hash is read only when mtime and size both match.
bool DocumentManager::matchesOwnSave(const QString &path) const
{
    const auto it = m_ownSaves.constFind(path);
    if (it == m_ownSaves.constEnd()) {
        return false;
    }
    const QFileInfo info(path);
    if (!info.exists() || info.size() != it->size || info.lastModified() != it->mtime) {
        return false;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    return QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha1) == it->sha1;
}

void DocumentManager::onFileChanged(const QString &path)
{
    // Spec 3.6: a program that saves by deleting and re-creating leaves the
    // path briefly absent, so a missing file is only reported 250 ms later.
    if (!QFile::exists(path)) {
        scheduleMissingRecheck(path, true);
        return;
    }
    reportChange(path);
}

void DocumentManager::reportChange(const QString &path)
{
    // Re-add to watcher (Qt removes it after notification, and an atomic
    // save replaces the inode it was watching)
    m_fileWatcher->addPath(path);
    if (matchesOwnSave(path)) {
        return;
    }
    emit fileExternallyModified(path);
}

void DocumentManager::checkMissing(Document *document)
{
    if (!document || !m_documents.contains(document) || document->isUntitled()
        || document->isMissingOnDisk() || QFile::exists(document->filePath()))
        return;
    scheduleMissingRecheck(document->filePath(), false);
}

// One recheck per path; a watcher event upgrades a pending focus check so a
// path found back still reaches the change flow.
void DocumentManager::scheduleMissingRecheck(const QString &path, bool fromWatcher)
{
    const auto pending = m_missingRechecks.find(path);
    if (pending != m_missingRechecks.end()) {
        *pending = *pending || fromWatcher;
        return;
    }
    m_missingRechecks.insert(path, fromWatcher);
    QTimer::singleShot(kMissingRecheckMs, this, [this, path]() { recheckMissing(path); });
}

// R2-2: back after a watcher event is the existing change flow (the reload
// bar); back after a focus check is nothing. A document closed, retargeted
// or marked missing meanwhile is left alone.
void DocumentManager::recheckMissing(const QString &path)
{
    const bool fromWatcher = m_missingRechecks.take(path);
    Document *doc = findDocument(path);
    if (!doc || doc->isMissingOnDisk())
        return;
    if (!QFile::exists(path)) {
        emit fileMissing(path);
        return;
    }
    if (fromWatcher)
        reportChange(path);
}

QList<DocumentManager::DocumentUnder> DocumentManager::documentsUnder(const QString &itemPath) const
{
    struct stat item {};
    if (::lstat(QFile::encodeName(itemPath).constData(), &item) != 0)
        return {};
    QList<DocumentUnder> found;
    for (Document *doc : m_documents) {
        if (doc->isUntitled() || doc->isMissingOnDisk() || !QFile::exists(doc->filePath()))
            continue;
        QString suffix;
        if (suffixBelow(doc->filePath(), item, &suffix))
            found.append(DocumentUnder{doc, suffix});
    }
    return found;
}

// G-1: identity is how documents are found before the call; a document is
// moved by the call only if the name it was opened by is gone afterwards.
QList<DocumentManager::DocumentUnder>
DocumentManager::displacedDocuments(const QList<DocumentUnder> &collected) const
{
    QList<DocumentUnder> displaced;
    for (const DocumentUnder &entry : collected) {
        Document *doc = entry.document;
        struct stat st {};
        if (doc && m_documents.contains(doc)
            && ::lstat(QFile::encodeName(doc->filePath()).constData(), &st) != 0)
            displaced.append(entry);
    }
    return displaced;
}

// Spec 3.4 (R1-7): every path-keyed state in the core follows the document.
void DocumentManager::retargetDocuments(const QList<DocumentUnder> &documents, const QString &newItemPath)
{
    bool recentChanged = false;
    for (const DocumentUnder &entry : displacedDocuments(documents)) {
        Document *doc = entry.document;
        const QString oldPath = doc->filePath();
        const QString newPath = entry.suffix.isEmpty() ? newItemPath
                                                       : newItemPath + QLatin1Char('/') + entry.suffix;
        doc->adoptMovedPath(newPath);
        m_fileWatcher->removePath(oldPath);
        m_fileWatcher->addPath(newPath);
        if (m_ownSaves.contains(oldPath))
            m_ownSaves.insert(newPath, m_ownSaves.take(oldPath));
        recentChanged = replaceRecentFile(oldPath, newPath) || recentChanged;
    }
    if (recentChanged) {
        Settings::instance().setRecentFiles(m_recentFiles);
        emit recentFilesChanged();
    }
}

// In place, so the list keeps its order; a stale entry already naming the
// new path is dropped rather than listed twice.
bool DocumentManager::replaceRecentFile(const QString &oldPath, const QString &newPath)
{
    const int index = m_recentFiles.indexOf(oldPath);
    if (index < 0)
        return false;
    QStringList updated;
    for (int i = 0; i < m_recentFiles.size(); ++i) {
        if (i == index)
            updated << newPath;
        else if (m_recentFiles.at(i) != newPath)
            updated << m_recentFiles.at(i);
    }
    m_recentFiles = updated;
    return true;
}
