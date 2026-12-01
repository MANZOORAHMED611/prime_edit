// B3: file safety on save and load (QA on 1.1.1).
// 1. An atomic save kept the mode but replaced the file's group, POSIX ACL and
//    user.* extended attributes with the temp file's defaults.
// 2. Reload cleared a read-only flag the user set (-ro), because the load
//    pipeline set read-only from the decode verdict alone.
// 3. Opening a FIFO blocked forever in open(2); device files were read as
//    text. Non-regular files are refused with a message, without blocking.
// 4. A reload whose buffer could not be built left the old text labelled with
//    the new file's encoding, line ending and read-only flag.
#include "support.h"

#include "core/document.h"

#include <QElapsedTimer>

#include <atomic>
#include <cerrno>
#include <chrono>
#include <fcntl.h>
#include <future>
#include <grp.h>
#include <pwd.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/xattr.h>
#include <unistd.h>
#include <vector>

namespace {

QByteArray nativePath(const QString &path) { return QFile::encodeName(path); }

// A supplementary group of this process other than its effective group, or -1.
gid_t otherOwnGroup()
{
    const int count = ::getgroups(0, nullptr);
    if (count <= 0)
        return gid_t(-1);
    std::vector<gid_t> groups(static_cast<size_t>(count));
    if (::getgroups(count, groups.data()) != count)
        return gid_t(-1);
    for (gid_t g : groups) {
        if (g != ::getegid())
            return g;
    }
    return gid_t(-1);
}

QByteArray readXattr(const QString &path, const char *name)
{
    const ssize_t size = ::getxattr(nativePath(path).constData(), name, nullptr, 0);
    if (size < 0)
        return QByteArray();
    QByteArray value(int(size), '\0');
    if (::getxattr(nativePath(path).constData(), name, value.data(), size_t(size)) != size)
        return QByteArray();
    return value;
}

void appendLe(QByteArray *out, quint32 value, int bytes)
{
    for (int i = 0; i < bytes; ++i)
        out->append(char((value >> (8 * i)) & 0xff));
}

// The kernel's system.posix_acl_access format (version 2, entries sorted by
// tag): user::rw- user:<uid>:r-- group::r-- mask::r-- other::---.
QByteArray aclGrantingRead(uid_t uid)
{
    struct Entry { quint32 tag, perm, id; };
    const quint32 none = 0xffffffffu;
    const Entry entries[] = {{0x01, 6, none}, {0x02, 4, quint32(uid)}, {0x04, 4, none},
                             {0x10, 4, none}, {0x20, 0, none}};
    QByteArray value;
    appendLe(&value, 2, 4);
    for (const Entry &e : entries) {
        appendLe(&value, e.tag, 2);
        appendLe(&value, e.perm, 2);
        appendLe(&value, e.id, 4);
    }
    return value;
}

// Loads path, appends a line and saves it back.
bool editAndSave(Document &doc, const QString &path)
{
    if (!doc.load(path))
        return false;
    doc.insert(doc.text().size(), QStringLiteral("more\n"));
    return doc.save() == SaveResult::Ok;
}

} // namespace

class TestB3FileSafety : public QObject
{
    Q_OBJECT

private slots:
    void cleanup() { Document::setBufferFailureForTest(false); }

    // Bug 1: the group survives an atomic save when the user may set it.
    void saveKeepsGroup()
    {
        const gid_t group = otherOwnGroup();
        if (group == gid_t(-1))
            QSKIP("this user belongs to no group besides its primary one");
        regression::TempDir dir;
        const QString path = dir.filePath(QStringLiteral("grouped.txt"));
        QVERIFY(regression::writeBytes(path, "text\n"));
        QVERIFY(::chown(nativePath(path).constData(), uid_t(-1), group) == 0);
        QVERIFY(::chmod(nativePath(path).constData(), 0640) == 0);
        Document doc;
        QVERIFY(editAndSave(doc, path));
        QVERIFY2(!doc.lastSaveWasDirect(), "a group the user is in needs no in-place write");
        struct stat st {};
        QVERIFY(::stat(nativePath(path).constData(), &st) == 0);
        QCOMPARE(st.st_gid, group);
        QCOMPARE(st.st_mode & 07777, mode_t(0640));
        QCOMPARE(regression::readBytes(path), QByteArray("text\nmore\n"));
    }

    // Bug 1: a POSIX ACL (stored as system.posix_acl_access) survives a save.
    void saveKeepsAcl()
    {
        const passwd *nobody = ::getpwnam("nobody");
        if (!nobody)
            QSKIP("no 'nobody' user to grant an ACL entry to");
        regression::TempDir dir;
        const QString path = dir.filePath(QStringLiteral("acl.txt"));
        QVERIFY(regression::writeBytes(path, "text\n"));
        const QByteArray acl = aclGrantingRead(nobody->pw_uid);
        if (::setxattr(nativePath(path).constData(), "system.posix_acl_access", acl.constData(),
                       size_t(acl.size()), 0) != 0) {
            QSKIP(qPrintable(QStringLiteral("filesystem rejects POSIX ACLs: %1").arg(qt_error_string(errno))));
        }
        const QByteArray before = readXattr(path, "system.posix_acl_access");
        QVERIFY(!before.isEmpty());
        Document doc;
        QVERIFY(editAndSave(doc, path));
        QCOMPARE(readXattr(path, "system.posix_acl_access"), before);
    }

    // Bug 1 (gate M1): a file without an access ACL gets none from the
    // folder's default ACL on save, which would widen access.
    void saveAddsNoInheritedAcl()
    {
        const passwd *nobody = ::getpwnam("nobody");
        if (!nobody)
            QSKIP("no 'nobody' user to grant an ACL entry to");
        regression::TempDir dir;
        const QByteArray acl = aclGrantingRead(nobody->pw_uid);
        if (::setxattr(nativePath(dir.path()).constData(), "system.posix_acl_default", acl.constData(),
                       size_t(acl.size()), 0) != 0) {
            QSKIP(qPrintable(QStringLiteral("filesystem rejects default ACLs: %1").arg(qt_error_string(errno))));
        }
        const QString path = dir.filePath(QStringLiteral("plain.txt"));
        QVERIFY(regression::writeBytes(path, "text\n"));
        ::removexattr(nativePath(path).constData(), "system.posix_acl_access");  // setfacl -b
        QVERIFY(::chmod(nativePath(path).constData(), 0640) == 0);
        QVERIFY(readXattr(path, "system.posix_acl_access").isEmpty());
        Document doc;
        QVERIFY(editAndSave(doc, path));
        QVERIFY2(readXattr(path, "system.posix_acl_access").isEmpty(),
                 "the save gave the file the folder's default ACL");
        struct stat st {};
        QVERIFY(::stat(nativePath(path).constData(), &st) == 0);
        QCOMPARE(st.st_mode & 07777, mode_t(0640));
    }

    // Bug 1: a user.* extended attribute survives a save, also through a symlink.
    void saveKeepsUserXattr()
    {
        regression::TempDir dir;
        const QString path = dir.filePath(QStringLiteral("xattr.txt"));
        const QString link = dir.filePath(QStringLiteral("link.txt"));
        QVERIFY(regression::writeBytes(path, "text\n"));
        if (::setxattr(nativePath(path).constData(), "user.prime", "kept", 4, 0) != 0)
            QSKIP(qPrintable(QStringLiteral("filesystem rejects user xattrs: %1").arg(qt_error_string(errno))));
        Document doc;
        QVERIFY(editAndSave(doc, path));
        QCOMPARE(readXattr(path, "user.prime"), QByteArray("kept"));

        QVERIFY(QFile::link(path, link));
        Document viaLink;
        QVERIFY(editAndSave(viaLink, link));
        QVERIFY(QFileInfo(link).isSymLink());
        QCOMPARE(readXattr(path, "user.prime"), QByteArray("kept"));
    }

    // Bug 2: a read-only flag the user set (-ro, View > Read-Only) survives reload.
    void reloadKeepsUserReadOnly()
    {
        regression::TempDir dir;
        const QString path = dir.filePath(QStringLiteral("locked.txt"));
        QVERIFY(regression::writeBytes(path, "text\n"));
        Document doc;
        QVERIFY(doc.load(path));
        QVERIFY(!doc.isReadOnly());
        doc.setReadOnly(true);  // what -ro does (MainWindow::applyOpenOptions)
        QVERIFY(regression::writeBytes(path, "changed on disk\n"));
        QVERIFY(doc.load(path));
        QVERIFY2(doc.isReadOnly(), "reload cleared the user's read-only flag");
        QCOMPARE(doc.text(), QStringLiteral("changed on disk\n"));
        QVERIFY(doc.reloadWithEncoding(QStringLiteral("ISO-8859-1")));
        QVERIFY2(doc.isReadOnly(), "Reload with Encoding cleared the user's read-only flag");
        doc.setReadOnly(false);  // the user unlocks it
        QVERIFY(doc.load(path));
        QVERIFY(!doc.isReadOnly());
    }

    // Bug 2: the automatic rules still apply both ways on reload.
    void reloadStillAppliesAutomaticRules()
    {
        if (::geteuid() == 0)
            QSKIP("root can write a file without write permission");
        regression::TempDir dir;
        const QString path = dir.filePath(QStringLiteral("auto.txt"));
        QVERIFY(regression::writeBytes(path, "text\n"));
        Document doc;
        QVERIFY(doc.load(path));
        QVERIFY(::chmod(nativePath(path).constData(), 0444) == 0);
        QVERIFY(doc.load(path));
        QVERIFY2(doc.isReadOnly(), "an unwritable file must reload read-only");
        QVERIFY(::chmod(nativePath(path).constData(), 0644) == 0);
        QVERIFY(doc.load(path));
        QVERIFY2(!doc.isReadOnly(), "a writable, lossless file must reload editable");
        QVERIFY(regression::writeBytes(path, QByteArray("abc\n\0def\n", 9)));  // NUL by a line break
        QVERIFY(doc.load(path));
        QVERIFY(doc.isReadOnly());
        QVERIFY(regression::writeBytes(path, "clean again\n"));
        QVERIFY(doc.load(path));
        QVERIFY2(!doc.isReadOnly(), "a file that now decodes losslessly must reload editable");
    }

    // Bug 3: a FIFO is refused at once instead of blocking in open(2).
    void openFifoDoesNotBlock()
    {
        regression::TempDir dir;
        const QString path = dir.filePath(QStringLiteral("pipe"));
        QVERIFY(::mkfifo(nativePath(path).constData(), 0600) == 0);
        Document doc;
        std::atomic<bool> done{false};
        auto loaded = std::async(std::launch::async, [&]() {
            const bool ok = doc.load(path);
            done = true;
            return ok;
        });
        if (loaded.wait_for(std::chrono::seconds(5)) != std::future_status::ready) {
            // Unblock the reader so the test can fail instead of hanging.
            const int fd = ::open(nativePath(path).constData(), O_WRONLY);
            if (fd >= 0)
                ::close(fd);
            loaded.wait();
            QFAIL("opening a FIFO blocked");
        }
        QVERIFY(!loaded.get());
        QVERIFY2(doc.lastError().contains(QStringLiteral("not a regular file")), qPrintable(doc.lastError()));
    }

    // Bug 3: device files (/dev/zero would be read without end) and sockets are
    // refused; directories stay refused.
    void openRefusesNonRegularFiles()
    {
        // Directly under /tmp, not $TMPDIR: ctest's per-suite TMPDIR is deep in
        // the build tree and a socket path must fit sun_path (108 bytes).
        QTemporaryDir dir(QStringLiteral("/tmp/pe-sock-XXXXXX"));
        QVERIFY(dir.isValid());
        const QString socketPath = dir.filePath(QStringLiteral("sock"));
        const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
        QVERIFY(fd >= 0);
        sockaddr_un addr {};
        addr.sun_family = AF_UNIX;
        qstrncpy(addr.sun_path, nativePath(socketPath).constData(), sizeof addr.sun_path);
        QVERIFY(::bind(fd, reinterpret_cast<sockaddr *>(&addr), sizeof addr) == 0);
        const QStringList paths{QStringLiteral("/dev/null"), QStringLiteral("/dev/zero"), socketPath};
        for (const QString &path : paths) {
            Document doc;
            QVERIFY2(!doc.load(path), qPrintable(path));
            QVERIFY2(doc.lastError().contains(QStringLiteral("not a regular file")),
                     qPrintable(path + QStringLiteral(": ") + doc.lastError()));
        }
        ::close(fd);
        Document doc;
        QVERIFY(!doc.load(dir.path()));
        QVERIFY(doc.lastError().contains(QStringLiteral("folder")));
    }

    // Bug 3: /proc files report size 0 but are regular and still open.
    void procFileStillOpens()
    {
        Document doc;
        QVERIFY(doc.load(QStringLiteral("/proc/self/status")));
        QVERIFY(doc.text().startsWith(QStringLiteral("Name:")));
    }

    // Bug 4: a reload whose buffer cannot be built changes nothing.
    void failedReloadIsAllOrNothing()
    {
        if (::geteuid() == 0)
            QSKIP("root can write a file without write permission");
        regression::TempDir dir;
        const QString path = dir.filePath(QStringLiteral("doc.txt"));
        QVERIFY(regression::writeBytes(path, "plain\nutf8\n"));
        Document doc;
        QVERIFY(doc.load(path));
        const QString encoding = doc.encoding();
        const Document::LineEnding ending = doc.lineEnding();
        QVERIFY(!doc.isReadOnly());
        // Latin-1 with CRLF, unwritable, and lossy enough to change every flag.
        QVERIFY(regression::writeBytes(path, QByteArray("caf\xe9\r\nb\r\0\n\0", 10)));
        QVERIFY(::chmod(nativePath(path).constData(), 0444) == 0);
        QSignalSpy readOnlySpy(&doc, &Document::readOnlyChanged);
        Document::setBufferFailureForTest(true);
        QVERIFY(!doc.load(path));
        QCOMPARE(doc.text(), QStringLiteral("plain\nutf8\n"));
        QCOMPARE(doc.encoding(), encoding);
        QCOMPARE(doc.lineEnding(), ending);
        QVERIFY2(!doc.isReadOnly(), "a failed reload changed the read-only flag");
        QVERIFY(!doc.wasDecodedLossily());
        QCOMPARE(readOnlySpy.count(), 0);
        QVERIFY(::chmod(nativePath(path).constData(), 0644) == 0);
    }
};

PRIMEEDIT_REGRESSION_MAIN(TestB3FileSafety)
#include "test_b3_file_safety.moc"
