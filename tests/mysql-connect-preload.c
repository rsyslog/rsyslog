/* SPDX-License-Identifier: Apache-2.0
 * Replace mysql_real_connect() with a probe that records whether two calls
 * overlap. Each call is held for RSYSLOG_MYSQL_CONNECT_HOLD_MS and then fails,
 * so no MySQL server is needed. nanosleep() is a cancellation point, like the
 * network waits in the real function.
 */
#include <mysql.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static pthread_mutex_t mut = PTHREAD_MUTEX_INITIALIZER;
static int active; /* guarded by mut */

MYSQL *mysql_real_connect(MYSQL *mysql,
                          const char *host,
                          const char *user,
                          const char *passwd,
                          const char *db,
                          unsigned int port,
                          const char *unix_socket,
                          unsigned long clientflag) {
    const char *const path = getenv("RSYSLOG_MYSQL_CONNECT_LOG");
    const char *const hold = getenv("RSYSLOG_MYSQL_CONNECT_HOLD_MS");
    const long ms = hold == NULL ? 0 : atol(hold);
    const struct timespec delay = {ms / 1000, (ms % 1000) * 1000000L};
    int others;
    FILE *const stream = path == NULL ? NULL : fopen(path, "a");

    pthread_mutex_lock(&mut);
    others = active++;
    pthread_mutex_unlock(&mut);

    (void)mysql;
    (void)host;
    (void)user;
    (void)passwd;
    (void)port;
    (void)unix_socket;
    (void)clientflag;
    if (stream != NULL) {
        fprintf(stream, "%s %s\n", others == 0 ? "single" : "overlap", db);
        fclose(stream);
    }
    nanosleep(&delay, NULL);
    pthread_mutex_lock(&mut);
    active--;
    pthread_mutex_unlock(&mut);
    return NULL;
}
