#pragma once

// T1 (spec 2026-12-02-folder-pane-stage2, section 6): FileOps unit tests and
// DocumentManager::documentsUnder. Split in two files sharing this header
// (500-line limit): test_s2_fileops.cpp and test_s2_fileops_trash.cpp.
//
// Trash isolation (R1-8, binding): this suite never enables QStandardPaths
// test mode, because Qt's home Trash then ignores XDG_DATA_HOME and the
// symlinked-XDG_DATA_HOME case (R2-3) could not be expressed. Instead main()
// refuses to run unless HOME is not the account's real home, and XDG_DATA_HOME,
// TMPDIR and the working directory all lie inside HOME. Every trash call is
// preceded by assertTrashIsolation(fixture).

#include "support.h"

#include "core/fileops.h"

#include <QDir>
#include <QFileInfo>
#include <QObject>
#include <QStandardPaths>

#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>

namespace s2fileops {

inline QByteArray enc(const QString &path)
{
    return QFile::encodeName(path);
}

inline bool lstatOk(const QString &path, struct stat *st = nullptr)
{
    struct stat local {};
    return ::lstat(enc(path).constData(), st ? st : &local) == 0;
}

inline QString canonicalHome()
{
    return QDir(QDir::homePath()).canonicalPath();
}

// True when path, resolved, is the test HOME or lies inside it.
inline bool insideHome(const QString &path)
{
    const QString resolved = QFileInfo(path).canonicalFilePath();
    return !resolved.isEmpty()
        && (resolved == canonicalHome() || resolved.startsWith(canonicalHome() + QLatin1Char('/')));
}

inline bool sameDeviceAsHome(const QString &path)
{
    struct stat home {}, item {};
    return ::stat(enc(QDir::homePath()).constData(), &home) == 0 && lstatOk(path, &item)
        && home.st_dev == item.st_dev;
}

// Spec 6: before acting, XDG_DATA_HOME (and the location Qt really uses for
// the home Trash) is under HOME, the fixture is on HOME's device, and the
// working directory is inside HOME, so Qt's cwd fallback stays inside it too.
inline bool trashIsolated(const QString &fixture)
{
    const QString xdg = qEnvironmentVariable("XDG_DATA_HOME");
    const QString qtData = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    return !QStandardPaths::isTestModeEnabled() && !xdg.isEmpty() && insideHome(xdg)
        && insideHome(qtData) && sameDeviceAsHome(fixture) && insideHome(QDir::currentPath());
}

#define S2_ASSERT_TRASH_ISOLATION(fixture) \
    QVERIFY2(s2fileops::trashIsolated(fixture), "trash isolation not met; refusing to trash")

// Points XDG_DATA_HOME at a fixture folder for one test, then restores it.
class DataHomeScope
{
public:
    explicit DataHomeScope(const QString &dataHome) : m_old(qgetenv("XDG_DATA_HOME"))
    {
        qputenv("XDG_DATA_HOME", enc(dataHome));
    }
    ~DataHomeScope() { qputenv("XDG_DATA_HOME", m_old); }

private:
    QByteArray m_old;
};

// Makes a fresh working directory inside the fixture for one test.
class CwdScope
{
public:
    explicit CwdScope(const QString &dir) : m_old(QDir::currentPath())
    {
        QDir().mkpath(dir);
        QDir::setCurrent(dir);
    }
    ~CwdScope() { QDir::setCurrent(m_old); }

private:
    QString m_old;
};

// Clears FileOps' test hooks when a test ends, whatever its outcome.
struct HooksScope {
    explicit HooksScope(const FileOps::TestHooks &hooks) { FileOps::setTestHooks(hooks); }
    ~HooksScope() { FileOps::setTestHooks(FileOps::TestHooks()); }
};

// Refuses to run outside the ctest isolation (support.h's guard enables
// QStandardPaths test mode, which this suite must not).
inline bool environmentIsolated()
{
    const passwd *pw = ::getpwuid(::getuid());
    const QString realHome = pw ? QDir(QFile::decodeName(pw->pw_dir)).canonicalPath() : QString();
    const QString tmp = qEnvironmentVariable("TMPDIR");
    if (realHome.isEmpty() || canonicalHome() == realHome)
        return false;
    // ctest names these inside HOME but does not create them; a path outside
    // HOME is never created here, and then fails the checks below.
    for (const char *var : {"XDG_DATA_HOME", "XDG_CONFIG_HOME"}) {
        const QString dir = QDir::cleanPath(qEnvironmentVariable(var));
        if (dir.startsWith(QDir::cleanPath(QDir::homePath()) + QLatin1Char('/')))
            QDir().mkpath(dir);
    }
    return !realHome.isEmpty() && canonicalHome() != realHome && !tmp.isEmpty() && insideHome(tmp) && insideHome(QDir::currentPath())
        && insideHome(qEnvironmentVariable("XDG_DATA_HOME"))
        && insideHome(qEnvironmentVariable("XDG_CONFIG_HOME"));
}

} // namespace s2fileops

class TestS2FileOps : public QObject
{
    Q_OBJECT

private slots:
    void cleanup();

    // test_s2_fileops.cpp
    void validateNameRules();
    void validateNameByteLimit();
    void insideRoot();
    void insideRootSymlinks();
    void insideRootGoneFolders();
    void createFileAndFolder();
    void createRefusesExisting();
    void renameNoReplaceRefusesExisting();
    void renameNoReplaceRaceTarget();
    void renameMovesLinkNotTarget();
    void countEntriesRules();
    void documentsUnderThroughLink();
    void documentsUnderLinkItemSkipsReal();
    void documentsUnderSkipsMissingAndUntitled();
    void retargetMovesPathKeyedState();
    void retargetThroughLinkAfterRename();
    void retargetLeavesHardLinkAlone();
    void displacedExcludesHardLink();

    // test_s2_fileops_trash.cpp
    void resolveTrashHomeDevice();
    void resolveTrashOtherDevice();
    void trashFileAndFolder();
    void trashRefusesDanglingLink();
    void trashRefusesUnusableTrash();
    void trashRefusesOtherDevice();
    void trashPostconditionMovesBack();
    void trashPostconditionStranded();
    void trashThroughSymlinkedDataHome();
};
