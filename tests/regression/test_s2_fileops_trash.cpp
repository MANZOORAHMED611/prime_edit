// T1, Trash half (spec 2026-12-02-folder-pane-stage2, sections 3.5 and 6):
// resolveTrash and moveToTrash's five steps. Every fixture, XDG_DATA_HOME and
// working directory is inside the test HOME, and each trash call is preceded
// by S2_ASSERT_TRASH_ISOLATION. No case can reach a real Trash.
#include "test_s2_fileops.h"

#include <QDirIterator>

using s2fileops::lstatOk;

namespace {

const QString kUid = QString::number(::getuid());

// A per-test data home and working directory, both inside the fixture.
struct TrashFixture {
    regression::TempDir tmp;
    QString dataHome = tmp.filePath(QStringLiteral("data"));
    QString trash = dataHome + QStringLiteral("/Trash");
    s2fileops::DataHomeScope dataScope{dataHome};
    s2fileops::CwdScope cwdScope{tmp.filePath(QStringLiteral("cwd"))};

    TrashFixture() { QDir().mkpath(dataHome); }
    QString cwd() const { return QDir::currentPath(); }
};

bool inTrash(const QString &trash, const QString &name)
{
    return lstatOk(trash + QStringLiteral("/files/") + name)
        && QFileInfo(trash + QStringLiteral("/info/") + name + QStringLiteral(".trashinfo")).isFile();
}

QStringList entriesBelow(const QString &dir)
{
    QStringList out;
    QDirIterator it(dir, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                    QDirIterator::Subdirectories);
    while (it.hasNext())
        out << it.next();
    return out;
}

} // namespace

void TestS2FileOps::resolveTrashHomeDevice()
{
    TrashFixture fx;
    const QString item = fx.tmp.filePath(QStringLiteral("a.txt"));
    QVERIFY(regression::writeBytes(item, "a\n"));
    QCOMPARE(FileOps::resolveTrash(item), fx.trash);
    QVERIFY2(!lstatOk(fx.trash), "resolveTrash must not create anything");
}

// A second device cannot be mounted here, so HOME's device id and the mount
// point are injected; the .Trash checks then run on real fixture folders.
void TestS2FileOps::resolveTrashOtherDevice()
{
    TrashFixture fx;
    const QString top = fx.tmp.filePath(QStringLiteral("mnt"));
    QVERIFY(QDir().mkpath(top + QStringLiteral("/sub")));
    const QString item = top + QStringLiteral("/sub/a.txt");
    QVERIFY(regression::writeBytes(item, "a\n"));
    struct stat st {};
    QVERIFY(lstatOk(item, &st));
    FileOps::TestHooks hooks;
    hooks.homeDevice = qint64(st.st_dev) + 1;
    hooks.mountPoint = top;
    const s2fileops::HooksScope scope(hooks);

    QCOMPARE(FileOps::resolveTrash(item), top + QStringLiteral("/.Trash-") + kUid);
    const QString dotTrash = top + QStringLiteral("/.Trash");
    QVERIFY(QDir().mkpath(dotTrash));
    QVERIFY(::chmod(s2fileops::enc(dotTrash).constData(), 0777) == 0);  // no sticky bit
    QCOMPARE(FileOps::resolveTrash(item), top + QStringLiteral("/.Trash-") + kUid);
    QVERIFY(::chmod(s2fileops::enc(dotTrash).constData(), 01777) == 0);
    QCOMPARE(FileOps::resolveTrash(item), dotTrash + QLatin1Char('/') + kUid);
    // A symlinked .Trash is never used, sticky target or not.
    QVERIFY(QDir(dotTrash).removeRecursively());
    const QString sticky = fx.tmp.filePath(QStringLiteral("sticky"));
    QVERIFY(QDir().mkpath(sticky));
    QVERIFY(::chmod(s2fileops::enc(sticky).constData(), 01777) == 0);
    QVERIFY(QFile::link(sticky, dotTrash));
    QCOMPARE(FileOps::resolveTrash(item), top + QStringLiteral("/.Trash-") + kUid);
}

void TestS2FileOps::trashFileAndFolder()
{
    TrashFixture fx;
    const QString file = fx.tmp.filePath(QStringLiteral("doomed.txt"));
    QVERIFY(regression::writeBytes(file, "bytes\n"));
    S2_ASSERT_TRASH_ISOLATION(file);
    FileOpResult result = FileOps::moveToTrash(file);
    QVERIFY2(result.ok, qPrintable(result.message));
    QVERIFY(!lstatOk(file));
    QVERIFY(inTrash(fx.trash, QStringLiteral("doomed.txt")));
    QCOMPARE(result.finalPath, fx.trash + QStringLiteral("/files/doomed.txt"));
    QCOMPARE(regression::readBytes(result.finalPath), QByteArray("bytes\n"));

    const QString folder = fx.tmp.filePath(QStringLiteral("folder"));
    QVERIFY(QDir().mkpath(folder + QStringLiteral("/.dot")));
    QVERIFY(regression::writeBytes(folder + QStringLiteral("/in.txt"), "in\n"));
    S2_ASSERT_TRASH_ISOLATION(folder);
    result = FileOps::moveToTrash(folder);
    QVERIFY2(result.ok, qPrintable(result.message));
    QVERIFY(!lstatOk(folder));
    QVERIFY(inTrash(fx.trash, QStringLiteral("folder")));
    QVERIFY(QFileInfo(fx.trash + QStringLiteral("/files/folder/.dot")).isDir());
    QVERIFY(entriesBelow(fx.cwd()).isEmpty());
}

void TestS2FileOps::trashRefusesDanglingLink()
{
    TrashFixture fx;
    const QString link = fx.tmp.filePath(QStringLiteral("dangling"));
    QVERIFY(QFile::link(fx.tmp.filePath(QStringLiteral("nowhere")), link));
    S2_ASSERT_TRASH_ISOLATION(link);
    const FileOpResult result = FileOps::moveToTrash(link);
    QVERIFY(!result.ok);
    QCOMPARE(result.kind, FileOpError::DanglingSymlink);
    QCOMPARE(result.message,
             QStringLiteral("'dangling' is a link to a file that does not exist; it was not moved."));
    QVERIFY(QFileInfo(link).isSymLink());
    QVERIFY(!lstatOk(fx.trash));
}

// R1-1: Qt would "succeed" into <cwd>/files/; FileOps refuses before calling it.
void TestS2FileOps::trashRefusesUnusableTrash()
{
    TrashFixture fx;
    QVERIFY(regression::writeBytes(fx.trash, "not a folder\n"));
    const QString item = fx.tmp.filePath(QStringLiteral("keep.txt"));
    QVERIFY(regression::writeBytes(item, "keep\n"));
    S2_ASSERT_TRASH_ISOLATION(item);
    const FileOpResult result = FileOps::moveToTrash(item);
    QVERIFY(!result.ok);
    QCOMPARE(result.kind, FileOpError::NoUsableTrash);
    QVERIFY(result.message.contains(QStringLiteral("there is no usable Trash for this location")));
    QVERIFY(result.message.contains(QStringLiteral("PrimeEdit never deletes files permanently")));
    QCOMPARE(regression::readBytes(item), QByteArray("keep\n"));
    QCOMPARE(result.finalPath, item);
    QVERIFY(!lstatOk(fx.cwd() + QStringLiteral("/files")));
    QVERIFY(!lstatOk(fx.cwd() + QStringLiteral("/info")));
    QVERIFY(entriesBelow(fx.cwd()).isEmpty());
    QCOMPARE(regression::readBytes(fx.trash), QByteArray("not a folder\n"));

    // A Trash whose files/ is not a folder is unusable too.
    QVERIFY(QFile::remove(fx.trash));
    QVERIFY(QDir().mkpath(fx.trash + QStringLiteral("/info")));
    QVERIFY(regression::writeBytes(fx.trash + QStringLiteral("/files"), "x"));
    QCOMPARE(FileOps::moveToTrash(item).kind, FileOpError::NoUsableTrash);
    QVERIFY(lstatOk(item));
}

// Step 3: the item and the resolved Trash on different devices. The mount
// point is injected as a writable folder of another device (tmpfs); nothing
// is created there, and Qt is never called.
void TestS2FileOps::trashRefusesOtherDevice()
{
    TrashFixture fx;
    const QString item = fx.tmp.filePath(QStringLiteral("item.txt"));
    QVERIFY(regression::writeBytes(item, "i\n"));
    struct stat itemSt {};
    QVERIFY(lstatOk(item, &itemSt));
    QString other;
    for (const QString &candidate : {QStringLiteral("/dev/shm"), QStringLiteral("/run/user/") + kUid}) {
        struct stat st {};
        if (::stat(s2fileops::enc(candidate).constData(), &st) == 0 && st.st_dev != itemSt.st_dev
            && ::access(s2fileops::enc(candidate).constData(), W_OK) == 0) {
            other = candidate;
            break;
        }
    }
    if (other.isEmpty())
        QSKIP("no writable folder on another device to stand in for a mount point");
    const bool hadTrash = lstatOk(other + QStringLiteral("/.Trash-") + kUid);
    FileOps::TestHooks hooks;
    hooks.homeDevice = qint64(itemSt.st_dev) + 1;
    hooks.mountPoint = other;
    const s2fileops::HooksScope scope(hooks);
    S2_ASSERT_TRASH_ISOLATION(item);
    const FileOpResult result = FileOps::moveToTrash(item);
    QCOMPARE(result.kind, FileOpError::NoUsableTrash);
    QVERIFY(lstatOk(item));
    QCOMPARE(lstatOk(other + QStringLiteral("/.Trash-") + kUid), hadTrash);
    QVERIFY(!lstatOk(fx.trash));
}

// Step 5 (R1-1): with the precheck skipped, Qt meets an unusable Trash and
// really reports a fileName() in <cwd>/files/. The item comes back, the stray
// .trashinfo is removed, and the failure is reported.
void TestS2FileOps::trashPostconditionMovesBack()
{
    TrashFixture fx;
    QVERIFY(regression::writeBytes(fx.trash, "not a folder\n"));
    const QString item = fx.tmp.filePath(QStringLiteral("back.txt"));
    QVERIFY(regression::writeBytes(item, "back\n"));
    QString reported;
    FileOps::TestHooks hooks;
    hooks.skipTrashPrecheck = true;
    hooks.afterQtTrash = [&reported](const QString &path) { reported = path; };
    const s2fileops::HooksScope scope(hooks);
    S2_ASSERT_TRASH_ISOLATION(item);
    const FileOpResult result = FileOps::moveToTrash(item);

    QCOMPARE(reported, fx.cwd() + QStringLiteral("/files/back.txt"));  // Qt's fallback happened
    QVERIFY(!result.ok);
    QCOMPARE(result.kind, FileOpError::TrashMisplaced);
    QCOMPARE(result.finalPath, item);
    QCOMPARE(regression::readBytes(item), QByteArray("back\n"));
    QVERIFY(!lstatOk(fx.cwd() + QStringLiteral("/files/back.txt")));
    QVERIFY(!lstatOk(fx.cwd() + QStringLiteral("/info/back.txt.trashinfo")));
    QVERIFY(result.message.contains(QStringLiteral("back.txt")));
}

// Step 5 when the move back fails: nothing is deleted and the message names
// exactly where the item is.
void TestS2FileOps::trashPostconditionStranded()
{
    TrashFixture fx;
    QVERIFY(regression::writeBytes(fx.trash, "not a folder\n"));
    const QString item = fx.tmp.filePath(QStringLiteral("stuck.txt"));
    QVERIFY(regression::writeBytes(item, "stuck\n"));
    FileOps::TestHooks hooks;
    hooks.skipTrashPrecheck = true;
    hooks.afterQtTrash = [item](const QString &) { regression::writeBytes(item, "newcomer\n"); };
    const s2fileops::HooksScope scope(hooks);
    S2_ASSERT_TRASH_ISOLATION(item);
    const FileOpResult result = FileOps::moveToTrash(item);

    const QString stranded = fx.cwd() + QStringLiteral("/files/stuck.txt");
    QVERIFY(!result.ok);
    QCOMPARE(result.kind, FileOpError::TrashStranded);
    QCOMPARE(result.finalPath, stranded);
    QVERIFY(result.message.contains(stranded));
    QCOMPARE(regression::readBytes(stranded), QByteArray("stuck\n"));
    QCOMPARE(regression::readBytes(item), QByteArray("newcomer\n"));
    QVERIFY(lstatOk(fx.cwd() + QStringLiteral("/info/stuck.txt.trashinfo")));
}

// R2-3: XDG_DATA_HOME reached through a symlink is not a false failure.
void TestS2FileOps::trashThroughSymlinkedDataHome()
{
    regression::TempDir tmp;
    const QString realData = tmp.filePath(QStringLiteral("realdata"));
    QVERIFY(QDir().mkpath(realData));
    const QString linkData = tmp.filePath(QStringLiteral("linkdata"));
    QVERIFY(QFile::link(realData, linkData));
    const s2fileops::DataHomeScope dataScope(linkData + QStringLiteral("/./"));
    const s2fileops::CwdScope cwdScope(tmp.filePath(QStringLiteral("cwd")));
    const QString item = tmp.filePath(QStringLiteral("viaLink.txt"));
    QVERIFY(regression::writeBytes(item, "v\n"));
    S2_ASSERT_TRASH_ISOLATION(item);
    const FileOpResult result = FileOps::moveToTrash(item);
    QVERIFY2(result.ok, qPrintable(result.message));
    QVERIFY(inTrash(realData + QStringLiteral("/Trash"), QStringLiteral("viaLink.txt")));
    QVERIFY(!lstatOk(item));
    QVERIFY(entriesBelow(QDir::currentPath()).isEmpty());
}
