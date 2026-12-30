/* SPDX-License-Identifier: Apache-2.0 */
/* Regression tests for impcap payload boundaries, using in-memory frames:
 * - llc_parse() must skip the 5-byte SNAP header before dispatching, so the
 *   IPv4 header behind it is decoded (IP_ihl == 5).
 * - Payload and Ethernet padding are told apart by the IPv4/IPv6 length
 *   fields, so two payload bytes starting with a zero byte are kept in a
 *   60-byte frame. An IPv6 payload length of 0 (jumbogram, BIG TCP) keeps
 *   the captured length.
 * Oracle: every CHECK must hold; the first failing one prints its line and
 * the program exits 1. The old code fails the SNAP and the padding checks. */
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
    /* The IP lengths retain two zero bytes and exclude link padding. */
    unsigned char frame[60] = {[12] = 8, [14] = 0x45, [17] = 22, [23] = 253};
    obj = json_object_new_object();
    tail = eth_parse(frame, sizeof(frame), obj);
    CHECK(tail && tail->size == 2 && tail->pData[0] == 0);
    free(tail);
    json_object_put(obj);
    unsigned char v6[60] = {[12] = 0x86, [13] = 0xdd, [14] = 0x60, [19] = 2, [20] = 253};
    obj = json_object_new_object();
    tail = eth_parse(v6, sizeof(v6), obj);
    CHECK(tail && tail->size == 2);
    free(tail);
    json_object_put(obj);
    /* IPv6 payload length 0 (jumbogram, BIG TCP GSO): keep the captured
     * length, so the UDP header behind it is still decoded. */
    unsigned char v6zero[62] = {[12] = 0x86, [13] = 0xdd, [14] = 0x60, [20] = 17, [55] = 53, [57] = 53};
    obj = json_object_new_object();
    free(eth_parse(v6zero, sizeof(v6zero), obj));
    CHECK(fjson_object_object_get_ex(obj, "net_src_port", &field) && json_object_get_int(field) == 53);
    json_object_put(obj);
    return 0;
}
