/* SPDX-License-Identifier: Apache-2.0 */

/* A testing tool that tries to emit message given as argument
 * to the journal, and, if succceds (at least per journald retcode).
 * If whole operation is successful there is need to actually check
 * that message is present in journal (also veryfing journal read perms)
 *
 * Retcodes:	0 - success
 * 		1 - wrong arguments (expects exactly one)
 * 		2 - failed to open journal for writing
 * 		3 - failed to actually write message to journal
 *
 * Part of the testbench for rsyslog.
 *
 * Copyright 2018 Red Hat Inc.
 *
 * This file is part of rsyslog.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *       http://www.apache.org/licenses/LICENSE-2.0
 *       -or-
 *       see COPYING.ASL20 in the source distribution
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */
#include <config.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <syslog.h>
#include <unistd.h>
#include <sys/uio.h>
#include <systemd/sd-journal.h>

static int hexval(const char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}


static int decode_hex(const char *hex, unsigned char **value, size_t *value_len) {
    const size_t hex_len = strlen(hex);
    unsigned char *buf;
    size_t i;

    if ((hex_len & 1) != 0) return -1;
    buf = malloc(hex_len / 2 + 1);
    if (buf == NULL) return -1;
    for (i = 0; i < hex_len; i += 2) {
        const int hi = hexval(hex[i]);
        const int lo = hexval(hex[i + 1]);
        if (hi < 0 || lo < 0) {
            free(buf);
            return -1;
        }
        buf[i / 2] = (unsigned char)((hi << 4) | lo);
    }
    *value = buf;
    *value_len = hex_len / 2;
    return 0;
}


static int make_field(const char *name, const unsigned char *value, const size_t value_len, struct iovec *iov) {
    const size_t name_len = strlen(name);
    unsigned char *field;

    if (value_len > SIZE_MAX - name_len - 1) return -1;
    field = malloc(name_len + 1 + value_len);
    if (field == NULL) return -1;
    memcpy(field, name, name_len);
    field[name_len] = '=';
    memcpy(field + name_len + 1, value, value_len);
    iov->iov_base = field;
    iov->iov_len = name_len + 1 + value_len;
    return 0;
}


static int send_hex_fields(const char *message, const char *identifier_hex, const char *pid_hex) {
    unsigned char *identifier = NULL;
    unsigned char *pid = NULL;
    struct iovec iov[3] = {{0}};
    size_t identifier_len = 0;
    size_t pid_len = 0;
    int r = -1;

    if (decode_hex(identifier_hex, &identifier, &identifier_len) != 0 || decode_hex(pid_hex, &pid, &pid_len) != 0 ||
        make_field("MESSAGE", (const unsigned char *)message, strlen(message), &iov[0]) != 0 ||
        make_field("SYSLOG_IDENTIFIER", identifier, identifier_len, &iov[1]) != 0 ||
        make_field("SYSLOG_PID", pid, pid_len, &iov[2]) != 0) {
        fprintf(stderr, "failed to construct binary journal fields\n");
        goto done;
    }

    r = sd_journal_sendv(iov, 3);
    if (r < 0) fprintf(stderr, "failed to submit binary journal fields: %s\n", strerror(-r));

done:
    free(identifier);
    free(pid);
    free(iov[0].iov_base);
    free(iov[1].iov_base);
    free(iov[2].iov_base);
    return r < 0 ? 3 : 0;
}


int main(int argc, char *argv[]) {
    if (argc == 5 && strcmp(argv[1], "--fields-hex") == 0) {
        return send_hex_fields(argv[2], argv[3], argv[4]);
    }
    if (argc != 2) {
        fprintf(stderr,
                "usage: journal_print \"message\"\n"
                "       journal_print --fields-hex \"message\" identifier-hex pid-hex\n");
        return 1;
    }

    /* First, we need to determine whether journal is running at all */
    int fd;
    FILE *log;
    fd = sd_journal_stream_fd("imjournal_test", LOG_WARNING, 0);
    if (fd < 0) {
        fprintf(stderr, "Failed to create journal fd: %s\n", strerror(-fd));
        return 2;
    }
    log = fdopen(fd, "w");
    if (!log) {
        fprintf(stderr, "Failed to create file object: %m\n");
        close(fd);
        return 2;
    }

    /* Now we can try inserting something */
    if (fprintf(log, "%s\n", argv[1]) <= 0) {
        fprintf(stderr, "Failed to write to journal log: %m\n");
        fclose(log);
        return 3;
    }
    if (fflush(log) != 0) {
        fprintf(stderr, "Failed to flush journal log: %m\n");
        fclose(log);
        return 3;
    }
    if (fclose(log) != 0) {
        fprintf(stderr, "Failed to close journal log: %m\n");
        return 3;
    }

    return (0);
}
