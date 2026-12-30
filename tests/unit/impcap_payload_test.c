/* SPDX-License-Identifier: Apache-2.0 */
/* Regression test for impcap payload boundaries, using in-memory frames:
 * - llc_parse() must skip the 5-byte SNAP header before dispatching, so the
 *   IPv4 header behind it is decoded (IP_ihl == 5).
 * Oracle: every CHECK must hold; the first failing one prints its line and
 * the program exits 1. The old code fails the SNAP check. */
#include "config.h"
#include <stdlib.h>
#include <stdio.h>
#include "contrib/impcap/parsers.h"
int Debug = 0;
void r_dbgprintf(const char *srcname, const char *fmt, ...) {
    (void)srcname;
    (void)fmt;
}
#define CHECK(x)                                              \
    do {                                                      \
        if (!(x)) {                                           \
            fprintf(stderr, "failed at line %d\n", __LINE__); \
            return 1;                                         \
        }                                                     \
    } while (0)
int main(void) {
    /* The protocol following the OUI identifies the bytes after SNAP. */
    unsigned char snap[28] = {0xaa, 0xaa, 3, 0, 0, 0, 8, 0, 0x45, 0, 0, 20, 0, 0, 0, 0, 64, 253};
    struct json_object *obj = json_object_new_object(), *field = NULL;
    data_ret_t *tail = llc_parse(snap, sizeof(snap), obj);
    CHECK(tail && tail->size == 0);
    CHECK(fjson_object_object_get_ex(obj, "IP_ihl", &field) && json_object_get_int(field) == 5);
    free(tail);
    json_object_put(obj);
    return 0;
}
