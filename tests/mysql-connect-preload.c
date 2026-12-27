/* SPDX-License-Identifier: Apache-2.0
 * Replace mysql_real_connect() with a probe, so that no MySQL server is needed.
 * It logs one line per call and always fails.
 *
 * A call with CLIENT_REMEMBER_OPTIONS is ommysql's read of the option files. It
 * is held for 100 ms and logged as "read" or, when another one is active at the
 * same time, as "read-overlap".
 *
 * Any other call is a real connect. It is logged as "connect-unread" when its
 * handle was not used for a read before. RSYSLOG_MYSQL_CONNECT_PEERS calls must
 * be inside the function at the same time: the probe waits up to 20 seconds for
 * them and logs "connect-parallel" or "connect-alone". With 0 peers it logs
 * "connect-hang" and blocks for 10 minutes, like a server that never answers.
 * The waits are cancellation points, like those in the real function.
 */
#include <mysql.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#define MAX_HANDLES 64

static pthread_mutex_t mut = PTHREAD_MUTEX_INITIALIZER;
static int readers; /* guarded by mut */
static int connects; /* guarded by mut */
static const MYSQL *read_handles[MAX_HANDLES]; /* guarded by mut */
static int n_read_handles; /* guarded by mut */

static void log_call(const char *const what, const char *const db) {
    const char *const path = getenv("RSYSLOG_MYSQL_CONNECT_LOG");
    FILE *const stream = path == NULL ? NULL : fopen(path, "a");

    if (stream != NULL) {
        fprintf(stream, "%s %s\n", what, db == NULL ? "-" : db);
        fclose(stream);
    }
}

static void sleep_ms(const long ms) {
    const struct timespec delay = {ms / 1000, (ms % 1000) * 1000000L};
    nanosleep(&delay, NULL);
}

static void read_options(const MYSQL *const mysql) {
    int others;

    pthread_mutex_lock(&mut);
    others = readers++;
    if (n_read_handles < MAX_HANDLES) read_handles[n_read_handles++] = mysql;
    pthread_mutex_unlock(&mut);
    log_call(others == 0 ? "read" : "read-overlap", NULL);
    sleep_ms(100);
    pthread_mutex_lock(&mut);
    readers--;
    pthread_mutex_unlock(&mut);
}

/* A handle address can be reused after mysql_close(), so take the entry out. */
static int take_read_handle(const MYSQL *const mysql) {
    int found = 0;

    pthread_mutex_lock(&mut);
    for (int i = 0; i < n_read_handles && !found; ++i) {
        if (read_handles[i] == mysql) {
            read_handles[i] = read_handles[--n_read_handles];
            found = 1;
        }
    }
    pthread_mutex_unlock(&mut);
    return found;
}

static void real_connect(const char *const db) {
    const char *const env = getenv("RSYSLOG_MYSQL_CONNECT_PEERS");
    const int peers = env == NULL ? 0 : atoi(env);
    int seen = 0;

    if (peers == 0) {
        log_call("connect-hang", db);
        sleep_ms(600000);
        return;
    }
    /* connects is never decremented: once all peers have been inside, later
     * retries pass at once.
     */
    pthread_mutex_lock(&mut);
    connects++;
    pthread_mutex_unlock(&mut);
    for (int i = 0; i < 2000 && seen < peers; ++i) {
        sleep_ms(10);
        pthread_mutex_lock(&mut);
        seen = connects;
        pthread_mutex_unlock(&mut);
    }
    log_call(seen >= peers ? "connect-parallel" : "connect-alone", db);
}

MYSQL *mysql_real_connect(MYSQL *mysql,
                          const char *host,
                          const char *user,
                          const char *passwd,
                          const char *db,
                          unsigned int port,
                          const char *unix_socket,
                          unsigned long clientflag) {
    (void)host;
    (void)user;
    (void)passwd;
    (void)port;
    (void)unix_socket;
    if (clientflag & CLIENT_REMEMBER_OPTIONS) {
        read_options(mysql);
    } else {
        if (!take_read_handle(mysql)) log_call("connect-unread", db);
        real_connect(db);
    }
    return NULL;
}
