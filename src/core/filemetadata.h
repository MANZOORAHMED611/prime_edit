#ifndef FILEMETADATA_H
#define FILEMETADATA_H

#include <QString>

#include <sys/types.h>

// What an atomic save (temp file + rename) must carry over from the file it
// replaces so the replacement differs from it only in the inode: the group,
// the permission bits (setuid/setgid/sticky included), the POSIX access ACL
// and the user.* extended attributes. Security labels (security.*) and
// trusted.* are left to the system. Raw xattrs only, so no libacl dependency:
// a POSIX ACL is stored as the system.posix_acl_access attribute.
namespace FileMetadata {

// True when this process may give a file it owns the group gid: its
// effective group or one of its supplementary groups (chown(2), non-root).
bool canSetGroup(gid_t gid);

// Copies the metadata above from the file at source (symlinks followed) onto
// the open file fd. False with errno set on the first step that fails.
bool copyOnto(const QString &source, int fd);

} // namespace FileMetadata

#endif // FILEMETADATA_H
