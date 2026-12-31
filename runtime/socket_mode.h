/* SPDX-License-Identifier: Apache-2.0 */
#ifndef INCLUDED_SOCKET_MODE_H
#define INCLUDED_SOCKET_MODE_H

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

/* The bound socket fd and the directory entry need not have the same
 * inode. Change the mode of the entry without following a final link.
 * If the system offers no way to do that, use chmod() after a check that the
 * entry is still the socket: a socket without the configured mode would stop
 * the input. Only a change between this check and chmod() is not noticed. */
static inline int setSocketMode(const char *path, mode_t mode) {
#if defined(AT_SYMLINK_NOFOLLOW) && defined(AT_FDCWD)
    if (fchmodat(AT_FDCWD, path, mode, AT_SYMLINK_NOFOLLOW) == 0) return 0;
    if (errno != EINVAL && errno != ENOTSUP && errno != ENOSYS) return -1;
#endif
#if defined(__linux__) && defined(O_PATH)
    /* Older Linux libc/kernel combinations lack no-follow chmod. Pin
     * the socket entry and operate on it through the descriptor. */
    const int fd = open(path, O_PATH | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return -1;
    struct stat st;
    int result = fstat(fd, &st);
    if (result == 0) {
        if (S_ISSOCK(st.st_mode)) {
            char link[64];
            snprintf(link, sizeof(link), "/proc/self/fd/%d", fd);
            result = chmod(link, mode);
            if (result != 0 && (errno == ENOENT || errno == ENOTDIR)) {
                /* no usable /proc, for example in a chroot */
                struct stat now;
                result = lstat(path, &now);
                if (result == 0) {
                    if (now.st_dev == st.st_dev && now.st_ino == st.st_ino) {
                        result = chmod(path, mode);
                    } else {
                        errno = EINVAL;
                        result = -1;
                    }
                }
            }
        } else {
            errno = EINVAL;
            result = -1;
        }
    }
    const int saved = errno;
    close(fd);
    errno = saved;
    return result;
#else
    struct stat st;
    if (lstat(path, &st) != 0) return -1;
    if (!S_ISSOCK(st.st_mode)) {
        errno = EINVAL;
        return -1;
    }
    return chmod(path, mode);
#endif
}

#endif
