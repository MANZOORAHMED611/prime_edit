#include "documentmanager.h"
#include "utf8scan.h"
#include "utils/settings.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QCryptographicHash>
#include <QStandardPaths>

DocumentManager &DocumentManager::instance()
{
    static DocumentManager instance;
    return instance;
}

DocumentManager::DocumentManager(QObject *parent)
    : QObject(parent)
{
    connect(&m_recoveryTimer, &QTimer::timeout, this, &DocumentManager::saveRecoveryData);

    m_fileWatcher = new QFileSystemWatcher(this);
    connect(m_fileWatcher, &QFileSystemWatcher::fileChanged,
            this, &DocumentManager::onFileChanged);

    // Load recent files from settings
    m_recentFiles = Settings::instance().recentFiles();
}

DocumentManager::~DocumentManager()
{
    stopRecoveryTimer();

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

Document *DocumentManager::openDocument(const QString &filePath)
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
    document->clearRecovery();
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

void DocumentManager::startRecoveryTimer()
{
    m_recoveryTimer.start(Settings::instance().autoSaveInterval());
}

void DocumentManager::stopRecoveryTimer()
{
    m_recoveryTimer.stop();
}

QStringList DocumentManager::recoverableDocuments() const
{
    QStringList result;
    QString recoveryPath = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/recovery";
    QDir dir(recoveryPath);

    if (dir.exists()) {
        QStringList files = dir.entryList(QStringList() << "*.recovery", QDir::Files);
        for (const QString &file : files) {
            result.append(dir.absoluteFilePath(file));
        }
    }

    return result;
}

void DocumentManager::recoverDocuments(const QStringList &paths)
{
    for (const QString &path : paths) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            continue;
        }

        QString recoveredText = Utf8Scan::toQString(file.readAll());
        file.close();

        Document *doc = createDocument();
        doc->restoreUnsavedText(recoveredText);

        // Remove the recovery file after loading
        QFile::remove(path);
    }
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
}

// Records what the save wrote, and watches the path: after Save As the
// document lives at a path the watcher has not seen yet.
void DocumentManager::onDocumentSaved(const QString &path, const QByteArray &sha1, qint64 size)
{
    m_ownSaves.insert(path, SaveRecord{QFileInfo(path).lastModified(), size, sha1});
    if (!m_fileWatcher->files().contains(path)) {
        m_fileWatcher->addPath(path);
    }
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
    // Re-add to watcher (Qt removes it after notification, and an atomic
    // save replaces the inode it was watching)
    if (QFile::exists(path)) {
        m_fileWatcher->addPath(path);
    }
    if (matchesOwnSave(path)) {
        return;
    }
    emit fileExternallyModified(path);
}

void DocumentManager::saveRecoveryData()
{
    for (Document *doc : m_documents) {
        if (doc->isModified()) {
            doc->saveRecovery();
        }
    }
}
