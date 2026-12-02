// T1 (spec 2026-12-02-folder-pane-stage2, section 6): FileOps name rules,
// root check, never-replace creation and rename, the folder count, and
// DocumentManager::documentsUnder / retargetDocuments. Trash cases are in
// test_s2_fileops_trash.cpp.
#include "test_s2_fileops.h"

#include "core/document.h"
#include "core/documentmanager.h"

#include <QSignalSpy>

#include <cstdio>
#include <unistd.h>

using s2fileops::lstatOk;

namespace {

QString repeated(const QString &unit, int times)
{
    QString out;
    for (int i = 0; i < times; ++i)
        out += unit;
    return out;
}

bool makeLink(const QString &target, const QString &link)
{
    return QFile::link(target, link);
}

} // namespace

void TestS2FileOps::cleanup()
{
    FileOps::setTestHooks(FileOps::TestHooks());
    DocumentManager::instance().closeAllDocuments();
}

void TestS2FileOps::validateNameRules()
{
    QVERIFY(FileOps::validateName(QStringLiteral("notes.txt")).ok);
    QVERIFY(FileOps::validateName(QStringLiteral(" padded ")).ok);  // kept, as file managers do
    QVERIFY(FileOps::validateName(QStringLiteral(".hidden")).ok);
    QVERIFY(FileOps::validateName(QStringLiteral("...")).ok);
    const QStringList refused = {QString(), QStringLiteral("   "), QStringLiteral("\t"),
                                 QStringLiteral("."), QStringLiteral(".."), QStringLiteral("a/b"),
                                 QStringLiteral("/"), QStringLiteral("a") + QChar(0) + QStringLiteral("b")};
    for (const QString &name : refused) {
        const FileOpResult result = FileOps::validateName(name);
        QVERIFY2(!result.ok, qPrintable(QStringLiteral("accepted '%1'").arg(name)));
        QCOMPARE(result.kind, FileOpError::InvalidName);
        QVERIFY(!result.message.isEmpty());
    }
}

// NAME_MAX counts UTF-8 bytes, not characters.
void TestS2FileOps::validateNameByteLimit()
{
    const QString twoByte = QString::fromUtf8("\xC3\xA9");      // é
    const QString threeByte = QString::fromUtf8("\xE2\x82\xAC");  // €
    QVERIFY(FileOps::validateName(QString(255, QLatin1Char('a'))).ok);
    QVERIFY(!FileOps::validateName(QString(256, QLatin1Char('a'))).ok);
    QVERIFY(FileOps::validateName(repeated(twoByte, 127) + QLatin1Char('a')).ok);  // 255 bytes
    QVERIFY(!FileOps::validateName(repeated(twoByte, 128)).ok);                     // 256 bytes
    QVERIFY(FileOps::validateName(repeated(threeByte, 85)).ok);                     // 255 bytes
    QVERIFY(!FileOps::validateName(repeated(threeByte, 85) + QLatin1Char('a')).ok); // 256 bytes
}

void TestS2FileOps::insideRoot()
{
    regression::TempDir tmp;
    const QString root = tmp.filePath(QStringLiteral("root"));
    QVERIFY(QDir().mkpath(root + QStringLiteral("/sub")));
    QVERIFY(QDir().mkpath(tmp.filePath(QStringLiteral("root2"))));
    QVERIFY(FileOps::isInsideRoot(root, root + QStringLiteral("/a.txt")));
    QVERIFY(FileOps::isInsideRoot(root, root + QStringLiteral("/sub")));
    QVERIFY(FileOps::isInsideRoot(root, root + QStringLiteral("/sub/new.txt")));
    QVERIFY(!FileOps::isInsideRoot(root, tmp.filePath(QStringLiteral("outside.txt"))));
    QVERIFY(!FileOps::isInsideRoot(root, root));  // its parent is outside
    QVERIFY(!FileOps::isInsideRoot(root, root + QStringLiteral("/sub/../../x.txt")));
    QVERIFY(FileOps::isInsideRoot(root, root + QStringLiteral("/sub/../y.txt")));
    // A sibling whose name starts with the root's name is outside.
    QVERIFY(!FileOps::isInsideRoot(root, tmp.filePath(QStringLiteral("root2/a.txt"))));
}

void TestS2FileOps::insideRootSymlinks()
{
    regression::TempDir tmp;
    const QString real = tmp.filePath(QStringLiteral("real"));
    QVERIFY(QDir().mkpath(real + QStringLiteral("/inner")));
    QVERIFY(QDir().mkpath(tmp.filePath(QStringLiteral("elsewhere"))));
    const QString rootLink = tmp.filePath(QStringLiteral("rootlink"));
    QVERIFY(makeLink(real, rootLink));
    // A symlinked root: items spelled through either path are inside.
    QVERIFY(FileOps::isInsideRoot(rootLink, real + QStringLiteral("/a.txt")));
    QVERIFY(FileOps::isInsideRoot(real, rootLink + QStringLiteral("/inner/a.txt")));
    // A link inside the root pointing out passes: the item itself is not resolved.
    const QString outLink = real + QStringLiteral("/out");
    QVERIFY(makeLink(tmp.filePath(QStringLiteral("elsewhere")), outLink));
    QVERIFY(FileOps::isInsideRoot(real, outLink));
    // ...but an item below that link is outside.
    QVERIFY(!FileOps::isInsideRoot(real, outLink + QStringLiteral("/x.txt")));
}

// R1-13: a folder that no longer exists has an empty canonical path.
void TestS2FileOps::insideRootGoneFolders()
{
    regression::TempDir tmp;
    const QString root = tmp.filePath(QStringLiteral("root"));
    QVERIFY(QDir().mkpath(root));
    QVERIFY(!FileOps::isInsideRoot(root, root + QStringLiteral("/gone/a.txt")));
    QVERIFY(!FileOps::isInsideRoot(tmp.filePath(QStringLiteral("noroot")),
                                   tmp.filePath(QStringLiteral("noroot/a.txt"))));
}

void TestS2FileOps::createFileAndFolder()
{
    regression::TempDir tmp;
    const QString file = tmp.filePath(QStringLiteral("new.txt"));
    FileOpResult result = FileOps::createFile(file);
    QVERIFY2(result.ok, qPrintable(result.message));
    QCOMPARE(result.finalPath, file);
    QVERIFY(QFileInfo(file).isFile());
    QCOMPARE(QFileInfo(file).size(), 0);

    const QString folder = tmp.filePath(QStringLiteral("newdir"));
    result = FileOps::createFolder(folder);
    QVERIFY2(result.ok, qPrintable(result.message));
    QVERIFY(QFileInfo(folder).isDir());
}

// C2: an existing file, folder or dangling symlink is never replaced.
void TestS2FileOps::createRefusesExisting()
{
    regression::TempDir tmp;
    const QString file = tmp.filePath(QStringLiteral("file.txt"));
    QVERIFY(regression::writeBytes(file, "keep\n"));
    const QString folder = tmp.filePath(QStringLiteral("folder"));
    QVERIFY(QDir().mkpath(folder));
    const QString dangling = tmp.filePath(QStringLiteral("dangling"));
    const QString danglingTarget = tmp.filePath(QStringLiteral("no-such-target"));
    QVERIFY(makeLink(danglingTarget, dangling));

    for (const QString &path : {file, folder, dangling}) {
        for (const FileOpResult &result : {FileOps::createFile(path), FileOps::createFolder(path)}) {
            QVERIFY2(!result.ok, qPrintable(path));
            QCOMPARE(result.kind, FileOpError::AlreadyExists);
            QCOMPARE(result.message, QStringLiteral("'%1' already exists.").arg(QFileInfo(path).fileName()));
        }
    }
    QCOMPARE(regression::readBytes(file), QByteArray("keep\n"));
    QVERIFY(QFileInfo(folder).isDir());
    QVERIFY(QFileInfo(dangling).isSymLink());
    QVERIFY(!lstatOk(danglingTarget));  // the link was not followed
}

void TestS2FileOps::renameNoReplaceRefusesExisting()
{
    regression::TempDir tmp;
    const QString from = tmp.filePath(QStringLiteral("a.txt"));
    const QString to = tmp.filePath(QStringLiteral("b.txt"));
    QVERIFY(regression::writeBytes(from, "a\n"));
    QVERIFY(regression::writeBytes(to, "b\n"));
    FileOpResult result = FileOps::renameNoReplace(from, to);
    QVERIFY(!result.ok);
    QCOMPARE(result.kind, FileOpError::AlreadyExists);
    QCOMPARE(result.message, QStringLiteral("'b.txt' already exists."));
    QCOMPARE(regression::readBytes(from), QByteArray("a\n"));
    QCOMPARE(regression::readBytes(to), QByteArray("b\n"));

    // Onto a dangling symlink: still EEXIST.
    const QString dangling = tmp.filePath(QStringLiteral("dangling"));
    QVERIFY(makeLink(tmp.filePath(QStringLiteral("nowhere")), dangling));
    result = FileOps::renameNoReplace(from, dangling);
    QCOMPARE(result.kind, FileOpError::AlreadyExists);
    QVERIFY(QFileInfo(dangling).isSymLink());

    const QString free = tmp.filePath(QStringLiteral("c.txt"));
    result = FileOps::renameNoReplace(from, free);
    QVERIFY2(result.ok, qPrintable(result.message));
    QCOMPARE(result.finalPath, free);
    QVERIFY(!lstatOk(from));
    QCOMPARE(regression::readBytes(free), QByteArray("a\n"));
}

// C2: a target created between the dialog and the call is not replaced.
void TestS2FileOps::renameNoReplaceRaceTarget()
{
    regression::TempDir tmp;
    const QString from = tmp.filePath(QStringLiteral("a.txt"));
    const QString to = tmp.filePath(QStringLiteral("late.txt"));
    QVERIFY(regression::writeBytes(from, "mine\n"));
    FileOps::TestHooks hooks;
    hooks.beforeRename = [to] { regression::writeBytes(to, "theirs\n"); };
    const s2fileops::HooksScope scope(hooks);
    const FileOpResult result = FileOps::renameNoReplace(from, to);
    QVERIFY(!result.ok);
    QCOMPARE(result.kind, FileOpError::AlreadyExists);
    QCOMPARE(regression::readBytes(to), QByteArray("theirs\n"));
    QCOMPARE(regression::readBytes(from), QByteArray("mine\n"));
}

void TestS2FileOps::renameMovesLinkNotTarget()
{
    regression::TempDir tmp;
    const QString target = tmp.filePath(QStringLiteral("target.txt"));
    QVERIFY(regression::writeBytes(target, "t\n"));
    const QString link = tmp.filePath(QStringLiteral("link"));
    QVERIFY(makeLink(target, link));
    const QString moved = tmp.filePath(QStringLiteral("link2"));
    const FileOpResult result = FileOps::renameNoReplace(link, moved);
    QVERIFY2(result.ok, qPrintable(result.message));
    QVERIFY(QFileInfo(moved).isSymLink());
    QCOMPARE(QFileInfo(moved).symLinkTarget(), target);
    QCOMPARE(regression::readBytes(target), QByteArray("t\n"));
}

void TestS2FileOps::countEntriesRules()
{
    regression::TempDir tmp;
    const QString dir = tmp.filePath(QStringLiteral("dir"));
    QVERIFY(QDir().mkpath(dir + QStringLiteral("/.git/objects")));
    QVERIFY(regression::writeBytes(dir + QStringLiteral("/.git/HEAD"), "ref\n"));
    QVERIFY(regression::writeBytes(dir + QStringLiteral("/.hidden"), "h\n"));
    QVERIFY(regression::writeBytes(dir + QStringLiteral("/a.txt"), "a\n"));
    const QString outside = tmp.filePath(QStringLiteral("outside"));
    QVERIFY(QDir().mkpath(outside));
    for (int i = 0; i < 5; ++i)
        QVERIFY(regression::writeBytes(outside + QStringLiteral("/f%1").arg(i), "x"));
    QVERIFY(makeLink(outside, dir + QStringLiteral("/linked")));
    // .git, .git/objects, .git/HEAD, .hidden, a.txt, linked (not followed).
    EntryCount count = FileOps::countEntries(dir);
    QCOMPARE(count.count, 6);
    QVERIFY(!count.overCap);
    count = FileOps::countEntries(dir, 6);
    QCOMPARE(count.count, 6);
    QVERIFY(!count.overCap);
    count = FileOps::countEntries(dir, 4);
    QCOMPARE(count.count, 4);
    QVERIFY(count.overCap);
}

// R2-1 (a): a document opened as root/link/x is found for root/real.
void TestS2FileOps::documentsUnderThroughLink()
{
    regression::TempDir tmp;
    const QString real = tmp.filePath(QStringLiteral("root/real"));
    QVERIFY(QDir().mkpath(real + QStringLiteral("/deep")));
    const QString link = tmp.filePath(QStringLiteral("root/link"));
    QVERIFY(makeLink(real, link));
    QVERIFY(regression::writeBytes(real + QStringLiteral("/deep/x.txt"), "x\n"));
    DocumentManager &manager = DocumentManager::instance();
    Document *viaLink = manager.openDocument(link + QStringLiteral("/deep/x.txt"));
    QVERIFY(viaLink);

    const QList<DocumentManager::DocumentUnder> found = manager.documentsUnder(real);
    QCOMPARE(found.size(), 1);
    QCOMPARE(found.first().document.data(), viaLink);
    QCOMPARE(found.first().suffix, QStringLiteral("deep/x.txt"));
    // The file itself is an item too, with an empty suffix.
    const auto self = manager.documentsUnder(real + QStringLiteral("/deep/x.txt"));
    QCOMPARE(self.size(), 1);
    QVERIFY(self.first().suffix.isEmpty());
}

// R2-1 (b): a document opened as root/real/x is not under the link root/link.
void TestS2FileOps::documentsUnderLinkItemSkipsReal()
{
    regression::TempDir tmp;
    const QString real = tmp.filePath(QStringLiteral("root/real"));
    QVERIFY(QDir().mkpath(real));
    const QString link = tmp.filePath(QStringLiteral("root/link"));
    QVERIFY(makeLink(real, link));
    QVERIFY(regression::writeBytes(real + QStringLiteral("/x.txt"), "x\n"));
    DocumentManager &manager = DocumentManager::instance();
    QVERIFY(manager.openDocument(real + QStringLiteral("/x.txt")));
    QVERIFY(manager.documentsUnder(link).isEmpty());
    QCOMPARE(manager.documentsUnder(tmp.filePath(QStringLiteral("root"))).size(), 1);
}

void TestS2FileOps::documentsUnderSkipsMissingAndUntitled()
{
    regression::TempDir tmp;
    const QString dir = tmp.filePath(QStringLiteral("dir"));
    QVERIFY(QDir().mkpath(dir));
    QVERIFY(regression::writeBytes(dir + QStringLiteral("/kept.txt"), "k\n"));
    QVERIFY(regression::writeBytes(dir + QStringLiteral("/gone.txt"), "g\n"));
    DocumentManager &manager = DocumentManager::instance();
    manager.createDocument();
    Document *kept = manager.openDocument(dir + QStringLiteral("/kept.txt"));
    Document *gone = manager.openDocument(dir + QStringLiteral("/gone.txt"));
    QVERIFY(kept && gone);
    QVERIFY(QFile::remove(dir + QStringLiteral("/gone.txt")));
    kept->markMissingOnDisk();
    QVERIFY(manager.documentsUnder(dir).isEmpty());
    QVERIFY(manager.documentsUnder(tmp.filePath(QStringLiteral("no-such-item"))).isEmpty());
}

// Spec 3.4 core: the document keeps its text, undo and modified state, and
// the watch, the own-save record and the recent-files entry follow the path.
void TestS2FileOps::retargetMovesPathKeyedState()
{
    regression::TempDir tmp;
    const QString dir = tmp.filePath(QStringLiteral("old"));
    QVERIFY(QDir().mkpath(dir));
    const QString oldPath = dir + QStringLiteral("/a.txt");
    QVERIFY(regression::writeBytes(oldPath, "one\n"));
    DocumentManager &manager = DocumentManager::instance();
    manager.clearRecentFiles();
    manager.addRecentFile(tmp.filePath(QStringLiteral("other.txt")));
    Document *doc = manager.openDocument(oldPath);
    manager.addRecentFile(tmp.filePath(QStringLiteral("newest.txt")));
    QVERIFY(doc);
    doc->setText(QStringLiteral("two\n"));
    QCOMPARE(doc->save(), SaveResult::Ok);  // a pending own-save record
    doc->setText(QStringLiteral("three\n"));
    QVERIFY(doc->isModified());

    const auto collected = manager.documentsUnder(dir);
    const QString newDir = tmp.filePath(QStringLiteral("new"));
    QVERIFY(FileOps::renameNoReplace(dir, newDir).ok);
    QSignalSpy external(&manager, &DocumentManager::fileExternallyModified);
    manager.retargetDocuments(collected, newDir);

    const QString newPath = newDir + QStringLiteral("/a.txt");
    QCOMPARE(doc->filePath(), newPath);
    QCOMPARE(doc->text(), QStringLiteral("three\n"));
    QVERIFY(doc->isModified());
    QVERIFY(doc->canUndo());
    QVERIFY(manager.watchedFiles().contains(newPath));
    QVERIFY(!manager.watchedFiles().contains(oldPath));
    QCOMPARE(manager.recentFiles().indexOf(newPath), 1);  // replaced in place
    QVERIFY(!manager.recentFiles().contains(oldPath));
    // G-2: a parent-folder rename gives the watcher nothing, so make it see the
    // new path without changing the content (chmod: IN_ATTRIB). Only the
    // re-keyed own-save record keeps that from looking like an external change.
    QVERIFY(QFile::setPermissions(newPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner));
    QTest::qWait(700);
    QVERIFY2(external.isEmpty(), "the rename right after a save was reported as an external change");
}

// G-1 (a), as a rename: root/link/x is gone once root/real is renamed (the
// link dangles), so the link-spelled document is still retargeted.
void TestS2FileOps::retargetThroughLinkAfterRename()
{
    regression::TempDir tmp;
    const QString real = tmp.filePath(QStringLiteral("root/real"));
    QVERIFY(QDir().mkpath(real));
    const QString link = tmp.filePath(QStringLiteral("root/link"));
    QVERIFY(makeLink(real, link));
    QVERIFY(regression::writeBytes(real + QStringLiteral("/x.txt"), "x\n"));
    DocumentManager &manager = DocumentManager::instance();
    Document *doc = manager.openDocument(link + QStringLiteral("/x.txt"));
    QVERIFY(doc);
    const auto collected = manager.documentsUnder(real);
    QCOMPARE(collected.size(), 1);
    const QString renamed = tmp.filePath(QStringLiteral("root/real2"));
    QVERIFY(FileOps::renameNoReplace(real, renamed).ok);
    manager.retargetDocuments(collected, renamed);
    QCOMPARE(doc->filePath(), renamed + QStringLiteral("/x.txt"));
}

// G-1 (c): another hard link of the renamed file is collected by identity, but
// its own path still exists, so the retarget leaves it completely alone.
void TestS2FileOps::retargetLeavesHardLinkAlone()
{
    regression::TempDir tmp;
    const QString a = tmp.filePath(QStringLiteral("a.txt"));
    const QString b = tmp.filePath(QStringLiteral("b.txt"));
    QVERIFY(regression::writeBytes(a, "shared\n"));
    QVERIFY(::link(QFile::encodeName(a).constData(), QFile::encodeName(b).constData()) == 0);
    DocumentManager &manager = DocumentManager::instance();
    manager.clearRecentFiles();
    Document *doc = manager.openDocument(b);
    QVERIFY(doc);
    const QStringList recentBefore = manager.recentFiles();
    const auto collected = manager.documentsUnder(a);
    QCOMPARE(collected.size(), 1);  // same inode: collected before the call
    const QString c = tmp.filePath(QStringLiteral("c.txt"));
    QVERIFY(FileOps::renameNoReplace(a, c).ok);
    QSignalSpy pathChanged(doc, &Document::filePathChanged);
    manager.retargetDocuments(collected, c);
    QCOMPARE(doc->filePath(), b);
    QCOMPARE(pathChanged.count(), 0);
    QVERIFY(manager.watchedFiles().contains(b));
    QVERIFY(!manager.watchedFiles().contains(c));
    QCOMPARE(manager.recentFiles(), recentBefore);
}

// G-1 (d): after a removal (the fixture's stand-in for a trash) only the
// documents whose own spelled path is gone are displaced; another hard link
// of the removed file is not.
void TestS2FileOps::displacedExcludesHardLink()
{
    regression::TempDir tmp;
    const QString a = tmp.filePath(QStringLiteral("a.txt"));
    const QString b = tmp.filePath(QStringLiteral("b.txt"));
    QVERIFY(regression::writeBytes(a, "shared\n"));
    QVERIFY(::link(QFile::encodeName(a).constData(), QFile::encodeName(b).constData()) == 0);
    DocumentManager &manager = DocumentManager::instance();
    Document *viaA = manager.openDocument(a);
    Document *viaB = manager.openDocument(b);
    QVERIFY(viaA && viaB);
    const auto collected = manager.documentsUnder(a);
    QCOMPARE(collected.size(), 2);
    QVERIFY(QFile::remove(a));
    const auto displaced = manager.displacedDocuments(collected);
    QCOMPARE(displaced.size(), 1);
    QCOMPARE(displaced.first().document.data(), viaA);
    QVERIFY(displaced.first().suffix.isEmpty());
    // A document closed after the collect is not displaced either.
    QVERIFY(manager.closeDocument(viaA, true));
    QTest::qWait(0);
    QVERIFY(manager.displacedDocuments(collected).isEmpty());
}

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("PrimeEditTests"));
    QCoreApplication::setApplicationName(QStringLiteral("PrimeEditTests"));
    if (!s2fileops::environmentIsolated()) {
        std::fprintf(stderr, "Refusing to run: HOME, TMPDIR, XDG dirs and cwd must be the ctest scratch HOME\n");
        return 2;
    }
    TestS2FileOps tc;
    return QTest::qExec(&tc, argc, argv) == 0 ? 0 : 1;
}

#include "test_s2_fileops.moc"
