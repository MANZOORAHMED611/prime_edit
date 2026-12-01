#include "remotefilestore.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <cerrno>
#include <sys/stat.h>

// ── RemoteFileStore ─────────────────────────────────────────────────

RemoteFileStore::RemoteFileStore()
    : m_dir(QDir::tempPath() + QStringLiteral("/prime-edit-remote-XXXXXX"))
{
}

bool RemoteFileStore::isValid() const
{
    return m_dir.isValid();
}

QString RemoteFileStore::path() const
{
    return m_dir.path();
}

QString RemoteFileStore::newLocalPath(const QString &remotePath)
{
    if (!m_dir.isValid())
        return QString();
    QString name = QFileInfo(remotePath).fileName();
    if (name.isEmpty() || name == QLatin1String(".") || name == QLatin1String(".."))
        name = QStringLiteral("remote-file");
    // mkdir, not mkpath: an existing entry (never expected) is skipped, not reused
    for (int attempt = 0; attempt < 1000; ++attempt) {
        const QString sub = m_dir.filePath(QString::number(++m_next));
        if (::mkdir(QFile::encodeName(sub).constData(), 0700) == 0)
            return sub + QLatin1Char('/') + name;
        if (errno != EEXIST)
            return QString();
    }
    return QString();
}

void RemoteFileStore::removeLocalCopy(const QString &localPath)
{
    const QString sub = QFileInfo(localPath).absolutePath();
    if (!m_dir.isValid() || QFileInfo(sub).absolutePath() != QFileInfo(m_dir.path()).absoluteFilePath())
        return;  // not a copy this store made
    QFile::remove(localPath);
    QDir().rmdir(sub);
}
