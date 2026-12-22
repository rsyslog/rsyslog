/* SPDX-License-Identifier: Apache-2.0 */
/* Solaris STREAMS input and a presence-only syslog door for imsolaris. */
#include "config.h"

#include <door.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stropts.h>
#include <sys/stat.h>
#include <sys/strlog.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "solaris_backend.h"
#include "debug.h"
#include "imsolaris.h"
#include "srUtils.h"

#define DOOR_PATH "/var/run/syslog_door"
#define LEGACY_PATH "/etc/.syslog_door"
#define LEGACY_TARGET "../var/run/syslog_door"

struct pollfd sun_Pfd = {.fd = -1};

static int active_door = -1;
static int created_door_file;
static int created_legacy_link;
static pthread_mutex_t server_lock = PTHREAD_MUTEX_INITIALIZER;
static unsigned int server_count;

/* A door call only checks liveness, so three concurrent servers suffice. */
static void *serve_door(void *unused __attribute__((unused))) {
    (void)pthread_setcancelstate(PTHREAD_CANCEL_DISABLE, NULL);
    (void)door_return(NULL, 0, NULL, 0);
    (void)pthread_mutex_lock(&server_lock);
    --server_count;
    (void)pthread_mutex_unlock(&server_lock);
    return NULL;
}

static void create_server(door_info_t *unused __attribute__((unused))) {
    pthread_attr_t attributes;
    pthread_t thread;

    (void)pthread_mutex_lock(&server_lock);
    if (server_count < 3 && pthread_attr_init(&attributes) == 0) {
        if (pthread_attr_setdetachstate(&attributes, PTHREAD_CREATE_DETACHED) == 0 &&
            pthread_create(&thread, &attributes, serve_door, NULL) == 0)
            ++server_count;
        (void)pthread_attr_destroy(&attributes);
    }
    (void)pthread_mutex_unlock(&server_lock);
}

/* The door is only a liveness signal; log records arrive through STREAMS. */
static void presence_call(void *cookie __attribute__((unused)),
                          char *data __attribute__((unused)),
                          size_t length __attribute__((unused)),
                          door_desc_t *descriptors __attribute__((unused)),
                          uint_t count __attribute__((unused))) {
    (void)door_return(NULL, 0, NULL, 0);
}

static rsRetVal fail_door(const char *operation) {
    int saved_errno = errno;
    char message[256];

    (void)snprintf(message, sizeof(message), "imsolaris: %s: %s", operation, strerror(saved_errno));
    imsolaris_logerror(saved_errno, message);
    return RS_RET_ERR_DOOR;
}

/* Do not detach or unlink a door that another process installed later. */
static int path_is_ours(void) {
    door_info_t info;
    int descriptor = open(DOOR_PATH, O_RDONLY | O_NOFOLLOW);
    int ours = 0;

    if (descriptor >= 0) {
        ours = door_info(descriptor, &info) == 0 && info.di_target == getpid();
        (void)close(descriptor);
    }
    return ours;
}

void sun_delete_doorfiles(void) {
    if (active_door < 0) return;

    if (path_is_ours()) {
        (void)fdetach(DOOR_PATH);
        if (created_door_file) (void)unlink(DOOR_PATH);
        if (created_legacy_link) {
            char target[sizeof(LEGACY_TARGET)];
            ssize_t length = readlink(LEGACY_PATH, target, sizeof(target));
            if (length == (ssize_t)(sizeof(LEGACY_TARGET) - 1) &&
                memcmp(target, LEGACY_TARGET, sizeof(LEGACY_TARGET) - 1) == 0)
                (void)unlink(LEGACY_PATH);
        }
    }
    (void)door_revoke(active_door);
    active_door = -1;
    created_door_file = 0;
    created_legacy_link = 0;
}

rsRetVal sun_open_door(void) {
    struct stat status;
    door_info_t info;
    int descriptor;
    int stale_door = 0;

    if (active_door >= 0) return RS_RET_OK;
    descriptor = open(DOOR_PATH, O_RDONLY | O_NOFOLLOW);
    if (descriptor >= 0) {
        if (door_info(descriptor, &info) == 0) {
            if (info.di_target > 0) {
                (void)close(descriptor);
                errno = EADDRINUSE;
                return fail_door("another syslog door is active");
            }
            stale_door = 1;
        } else if (fstat(descriptor, &status) < 0 || !S_ISREG(status.st_mode)) {
            (void)close(descriptor);
            errno = EINVAL;
            return fail_door("unexpected door path type");
        }
        (void)close(descriptor);
        if (stale_door && fdetach(DOOR_PATH) < 0) return fail_door("detach stale door");
    } else if (errno == ENOENT) {
        descriptor = open(DOOR_PATH, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0644);
        if (descriptor < 0) return fail_door("create door path");
        created_door_file = 1;
        /* syslog() clients must be able to open the door whatever our umask. */
        if (fchmod(descriptor, S_IRUSR | S_IWUSR | S_IRGRP | S_IROTH) < 0) {
            int saved_errno = errno;
            (void)close(descriptor);
            (void)unlink(DOOR_PATH);
            created_door_file = 0;
            errno = saved_errno;
            return fail_door("set door path permissions");
        }
        (void)close(descriptor);
    } else {
        return fail_door("inspect door path");
    }

    (void)door_server_create(create_server);
    active_door = door_create(presence_call, NULL, DOOR_REFUSE_DESC);
    if (active_door < 0) {
        int saved_errno = errno;
        if (created_door_file) (void)unlink(DOOR_PATH);
        created_door_file = 0;
        errno = saved_errno;
        return fail_door("create door");
    }
    if (fattach(active_door, DOOR_PATH) < 0) {
        int saved_errno = errno;
        (void)door_revoke(active_door);
        active_door = -1;
        if (created_door_file) (void)unlink(DOOR_PATH);
        created_door_file = 0;
        errno = saved_errno;
        return fail_door("attach door");
    }

    if (symlink(LEGACY_TARGET, LEGACY_PATH) == 0) {
        created_legacy_link = 1;
    } else if (errno != EEXIST && errno != EROFS) {
        DBGPRINTF("imsolaris: legacy door symlink unavailable: %s\n", strerror(errno));
    }
    return RS_RET_OK;
}

rsRetVal sun_openklog(char *name) {
    int descriptor;
    struct strioctl control = {0};

    descriptor = open(name, O_RDONLY);
    if (descriptor < 0) return RS_RET_ERR_OPEN_KLOG;
    if (fcntl(descriptor, F_SETFD, FD_CLOEXEC) < 0) {
        (void)close(descriptor);
        return RS_RET_ERR_OPEN_KLOG;
    }
    control.ic_cmd = I_CONSLOG;
    if (ioctl(descriptor, I_STR, &control) < 0) {
        (void)close(descriptor);
        return RS_RET_ERR_AQ_CONLOG;
    }
    sun_Pfd.fd = descriptor;
    sun_Pfd.events = POLLIN;
    return RS_RET_OK;
}
