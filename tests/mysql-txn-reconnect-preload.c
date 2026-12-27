/* SPDX-License-Identifier: Apache-2.0
 * Replace the MySQL client calls that ommysql uses for a transaction, so that no
 * MySQL server is needed. Every real connect gets a new number. Statements
 * and commits are logged as "<connection number> <statement>".
 *
 * The second data statement of the process fails once with CR_SERVER_LOST
 * (2013) and is logged with the suffix " LOST". All other calls succeed.
 * The test uses a single worker, so no locking is needed.
 */
#include <mysql.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int connection;
static int data_statements;
static unsigned int last_error;

static void log_call(const char *const what, const char *const suffix) {
    const char *const path = getenv("RSYSLOG_MYSQL_TXN_LOG");
    FILE *const stream = path == NULL ? NULL : fopen(path, "a");

    if (stream != NULL) {
        fprintf(stream, "%d %s%s\n", connection, what, suffix);
        fclose(stream);
    }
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
    (void)db;
    (void)port;
    (void)unix_socket;
    /* ommysql's read of the option files is not a real connect */
    if (clientflag & CLIENT_REMEMBER_OPTIONS) return NULL;
    ++connection;
    last_error = 0;
    return mysql;
}

int mysql_query(MYSQL *mysql, const char *q) {
    (void)mysql;
    last_error = 0;
    if (strcmp(q, "START TRANSACTION") != 0 && ++data_statements == 2) {
        log_call(q, " LOST");
        last_error = 2013;
        return 1;
    }
    log_call(q, "");
    return 0;
}

unsigned int mysql_errno(MYSQL *mysql) {
    (void)mysql;
    return last_error;
}

const char *mysql_error(MYSQL *mysql) {
    (void)mysql;
    return last_error == 0 ? "" : "Lost connection to MySQL server during query";
}

unsigned long mysql_get_server_version(MYSQL *mysql) {
    (void)mysql;
    return 80400;
}

/* The return type of the following functions differs between client libraries
 * (MySQL and MariaDB), so take it from the declaration in mysql.h.
 */
__typeof__(mysql_get_server_info((MYSQL *)0)) mysql_get_server_info(MYSQL *mysql) {
    static char version[] = "8.4.0";

    (void)mysql;
    return version;
}

__typeof__(mysql_autocommit((MYSQL *)0, 0)) mysql_autocommit(MYSQL *mysql,
                                                             __typeof__(mysql_autocommit((MYSQL *)0, 0)) mode) {
    (void)mysql;
    (void)mode;
    return 0;
}

__typeof__(mysql_commit((MYSQL *)0)) mysql_commit(MYSQL *mysql) {
    (void)mysql;
    log_call("COMMIT", "");
    return 0;
}
