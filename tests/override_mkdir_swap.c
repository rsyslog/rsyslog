/* SPDX-License-Identifier: Apache-2.0 */

/* LD_PRELOAD helper for omfile-dirgroup-swap.sh.
 *
 * It plays a local account that may write to the parent of a directory
 * rsyslogd creates and that wins the race for it: as soon as the directory has
 * been created, something else is put under its name.
 * - A directory whose last path component is RSYSLOG_TEST_MKDIR_LINK_NAME is
 *   replaced by a symbolic link to RSYSLOG_TEST_MKDIR_LINK_TARGET.
 * - One named RSYSLOG_TEST_MKDIR_MOVE_NAME is replaced by the existing
 *   directory RSYSLOG_TEST_MKDIR_MOVE_SOURCE.
 * - One named RSYSLOG_TEST_MKDIR_NOREAD_NAME loses the read permission of its
 *   owner, as a umask without that bit would do.
 * Both mkdir() and mkdirat() are wrapped, so the test does not depend on which
 * of them the daemon uses. A replacement that fails leaves the new directory
 * in place, which the test detects.
 */
#define _GNU_SOURCE

#include <dlfcn.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

typedef int (*mkdir_func_t)(const char *path, mode_t mode);
typedef int (*mkdirat_func_t)(int dirfd, const char *path, mode_t mode);

static int is_named(const char *const path, const char *const env_name) {
    const char *const name = getenv(env_name);
    const char *base = strrchr(path, '/');

    base = (base == NULL) ? path : base + 1;
    return name != NULL && strcmp(base, name) == 0;
}

static void replace_new_dir(const int dirfd, const char *const path) {
    const char *const link_target = getenv("RSYSLOG_TEST_MKDIR_LINK_TARGET");
    const char *const move_source = getenv("RSYSLOG_TEST_MKDIR_MOVE_SOURCE");
    struct stat sb;

    if (is_named(path, "RSYSLOG_TEST_MKDIR_NOREAD_NAME") && fstatat(dirfd, path, &sb, AT_SYMLINK_NOFOLLOW) == 0) {
        (void)fchmodat(dirfd, path, sb.st_mode & 07777 & ~S_IRUSR, 0);
    }

    if (link_target != NULL && is_named(path, "RSYSLOG_TEST_MKDIR_LINK_NAME")) {
        if (unlinkat(dirfd, path, AT_REMOVEDIR) == 0 && symlinkat(link_target, dirfd, path) != 0) {
            abort();
        }
    } else if (move_source != NULL && is_named(path, "RSYSLOG_TEST_MKDIR_MOVE_NAME")) {
        /* a directory may be renamed over an empty one */
        (void)renameat(AT_FDCWD, move_source, dirfd, path);
    }
}

int mkdir(const char *path, mode_t mode) {
    const mkdir_func_t real_mkdir = (mkdir_func_t)dlsym(RTLD_NEXT, "mkdir");
    const int r = real_mkdir(path, mode);

    if (r == 0) {
        replace_new_dir(AT_FDCWD, path);
    }
    return r;
}

int mkdirat(int dirfd, const char *path, mode_t mode) {
    const mkdirat_func_t real_mkdirat = (mkdirat_func_t)dlsym(RTLD_NEXT, "mkdirat");
    const int r = real_mkdirat(dirfd, path, mode);

    if (r == 0) {
        replace_new_dir(dirfd, path);
    }
    return r;
}
