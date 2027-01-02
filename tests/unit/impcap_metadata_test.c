/* SPDX-License-Identifier: Apache-2.0 */
/* Regression unit test for impcap metadata boundaries, with in-memory
 * capture records:
 * - SMB2 metadata only for a record that starts at the segment start,
 *   including the first segment of a longer record and coalesced records;
 * - IPv4 and IPv6 non-first fragments keep their bytes, get no ports and
 *   carry fragment fields;
 * - at most 128 HTTP header fields per record, with a truncation marker
 *   only when fields were dropped;
 * - DNS fields read without unaligned loads (alignment hardening).
 * Oracle: every CHECK must hold; a failed CHECK prints its line and the
 * program exits 1. In sanitizer builds an unaligned load aborts the test. */
#include "config.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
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
    /* Only a complete record may supply SMB2 metadata. */
    unsigned char smb[68] = {0, 0, 0, 64, 0xfe, 'S', 'M', 'B', 64};
    struct json_object *obj = json_object_new_object(), *field = NULL;
    free(smb_parse(smb, sizeof(smb), obj));
    CHECK(fjson_object_object_get_ex(obj, "SMB_version", &field) && json_object_get_int(field) == 2);
    json_object_put(obj);
    obj = json_object_new_object();
    free(smb_parse(smb + 4, 64, obj));
    CHECK(!fjson_object_object_get_ex(obj, "SMB_version", &field));
    json_object_put(obj);
    /* The first segment of a longer record (READ response) and two
     * coalesced records are decoded; a record shorter than the header is not. */
    unsigned char smbLong[68] = {0, 0, 0x10, 0, 0xfe, 'S', 'M', 'B', 64};
    unsigned char smbTwo[136] = {0, 0, 0, 64, 0xfe, 'S', 'M', 'B', 64, [68] = 0, 0, 0, 64, 0xfe, 'S', 'M', 'B', 64};
    unsigned char smbShort[68] = {0, 0, 0, 63, 0xfe, 'S', 'M', 'B', 64};
    unsigned char *smbCases[3] = {smbLong, smbTwo, smbShort};
    const int smbSizes[3] = {sizeof(smbLong), sizeof(smbTwo), sizeof(smbShort)};
    for (int i = 0; i < 3; i++) {
        obj = json_object_new_object();
        free(smb_parse(smbCases[i], smbSizes[i], obj));
        CHECK(fjson_object_object_get_ex(obj, "SMB_version", &field) == (i < 2));
        json_object_put(obj);
    }
    /* Both families preserve later fragment bytes without assigning ports. */
    unsigned char v4[28] = {0x45, 0, 0, 28, 0, 0, 0, 1, 64, 17};
    unsigned char v6[56] = {0x60, 0, 0, 0, 0, 16, 44, 64, [40] = 17, [43] = 8};
    for (int i = 0; i < 2; i++) {
        obj = json_object_new_object();
        data_ret_t *tail = i ? ipv6_parse(v6, sizeof(v6), obj) : ipv4_parse(v4, sizeof(v4), obj);
        CHECK(tail && tail->size == 8 && !fjson_object_object_get_ex(obj, "net_src_port", &field));
        CHECK(fjson_object_object_get_ex(obj, "IP_proto", &field) && json_object_get_int(field) == 17);
        /* IPv4 marks the fragment like IPv6 (offset 1 in 8-byte units). */
        CHECK(fjson_object_object_get_ex(obj, i ? "IP6_frag_offset" : "IP_frag_offset", &field) &&
              json_object_get_int(field) == 1);
        free(tail);
        json_object_put(obj);
    }
    /* Preserve the first 128 fields in order and omit later fields. */
    char http[4096] = "GET / HTTP/1.1\r\n";
    size_t used = strlen(http);
    for (int i = 1; i <= 129; i++) used += snprintf(http + used, sizeof(http) - used, "Key%d: ok\r\n", i);
    obj = json_object_new_object();
    free(http_parse((const uchar *)http, used, obj));
    struct json_object *fields = NULL;
    CHECK(fjson_object_object_get_ex(obj, "HTTP_header_fields", &fields));
    CHECK(fjson_object_object_get_ex(fields, "Key128", &field));
    CHECK(!fjson_object_object_get_ex(fields, "Key129", &field));
    CHECK(fjson_object_object_get_ex(obj, "HTTP_header_fields_truncated", &field) && json_object_get_boolean(field));
    json_object_put(obj);
    /* Exactly 128 fields are complete: no truncation marker. */
    used = strlen("GET / HTTP/1.1\r\n");
    http[used] = '\0';
    for (int i = 1; i <= 128; i++) used += snprintf(http + used, sizeof(http) - used, "Key%d: ok\r\n", i);
    obj = json_object_new_object();
    free(http_parse((const uchar *)http, used, obj));
    CHECK(!fjson_object_object_get_ex(obj, "HTTP_header_fields_truncated", &field));
    json_object_put(obj);
    /* DNS data can start at an odd offset (behind a 3-byte LLC header); the
     * header and question fields must be read without unaligned loads. With
     * -fsanitize=alignment an unaligned 16-bit load aborts this test. */
    static unsigned short dnsStore[11];
    unsigned char *const dns = (unsigned char *)dnsStore + 1;
    const unsigned char dnsMsg[19] = {0x12, 0x34, 0x01, 0x00, 0, 1, 0, 0, 0, 0, 0, 0, 1, 'a', 0, 0, 1, 0, 1};
    memcpy(dns, dnsMsg, sizeof(dnsMsg));
    obj = json_object_new_object();
    free(dns_parse(dns, sizeof(dnsMsg), obj));
    CHECK(fjson_object_object_get_ex(obj, "DNS_transaction_id", &field) && json_object_get_int(field) == 0x1234);
    CHECK(fjson_object_object_get_ex(obj, "DNS_QDCOUNT", &field) && json_object_get_int(field) == 1);
    json_object_put(obj);
    return 0;
}
