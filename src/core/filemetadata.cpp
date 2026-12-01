#include "filemetadata.h"

#include <QFile>

#include <cerrno>
#include <cstring>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>
#include <vector>

namespace {

const char kAclAccess[] = "system.posix_acl_access";

bool isCopiedAttribute(const char *name)
{
    return std::strncmp(name, "user.", 5) == 0 || std::strcmp(name, kAclAccess) == 0;
}

// The NUL-separated attribute names of path; empty when the filesystem has no
// extended attributes at all.
bool attributeNames(const char *path, std::vector<char> *names)
{
    const ssize_t size = ::listxattr(path, nullptr, 0);
    if (size < 0)
        return errno == ENOTSUP;
    names->resize(size_t(size));
    const ssize_t got = size > 0 ? ::listxattr(path, names->data(), names->size()) : 0;
    if (got < 0)
        return false;
    names->resize(size_t(got));
    return true;
}

bool copyAttribute(const char *path, const char *name, int fd)
{
    const ssize_t size = ::getxattr(path, name, nullptr, 0);
    if (size < 0)
        return errno == ENODATA;  // removed since it was listed
    std::vector<char> value(static_cast<size_t>(size));
    const ssize_t got = size > 0 ? ::getxattr(path, name, value.data(), value.size()) : 0;
    return got >= 0 && ::fsetxattr(fd, name, value.data(), size_t(got), 0) == 0;
}

// Without an access ACL on the original, the temp file must not keep the one
// it inherited from the folder's default ACL: that would widen access.
bool copyAttributes(const char *path, int fd)
{
    std::vector<char> names;
    if (!attributeNames(path, &names))
        return false;
    bool hadAcl = false;
    for (size_t i = 0; i < names.size(); i += std::strlen(names.data() + i) + 1) {
        const char *name = names.data() + i;
        hadAcl = hadAcl || std::strcmp(name, kAclAccess) == 0;
        if (isCopiedAttribute(name) && !copyAttribute(path, name, fd))
            return false;
    }
    return hadAcl || ::fremovexattr(fd, kAclAccess) == 0 || errno == ENODATA || errno == ENOTSUP;
}

} // namespace

bool FileMetadata::canSetGroup(gid_t gid)
{
    if (gid == ::getegid())
        return true;
    const int count = ::getgroups(0, nullptr);
    if (count <= 0)
        return false;
    std::vector<gid_t> groups(static_cast<size_t>(count));
    const int got = ::getgroups(count, groups.data());
    for (int i = 0; i < got; ++i) {
        if (groups[size_t(i)] == gid)
            return true;
    }
    return false;
}

// Group, then the ACL and xattrs, then the mode: setting or removing an ACL
// can rewrite the group permission bits (they hold the ACL mask), so the mode
// is checked last. For a file with an ACL the original's group bits are its
// mask, so the final chmod leaves the copied ACL as it was.
bool FileMetadata::copyOnto(const QString &source, int fd)
{
    const QByteArray path = QFile::encodeName(source);
    struct stat original {}, current {};
    if (::stat(path.constData(), &original) != 0 || ::fstat(fd, &current) != 0)
        return false;
    if (current.st_gid != original.st_gid && ::fchown(fd, uid_t(-1), original.st_gid) != 0)
        return false;
    if (!copyAttributes(path.constData(), fd) || ::fstat(fd, &current) != 0)
        return false;
    // Only when they differ: filesystems without POSIX modes (vfat) refuse a
    // chmod even to the mode they already report.
    const mode_t mode = original.st_mode & 07777;
    return (current.st_mode & 07777) == mode || ::fchmod(fd, mode) == 0;
}
