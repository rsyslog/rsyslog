/* SPDX-License-Identifier: Apache-2.0 */
/* Regression unit test for impcap metadata boundaries, with in-memory
 * capture records:
 * - SMB2 metadata only for a record that starts at the segment start,
 *   including the first segment of a longer record and coalesced records.
 * Oracle: every CHECK must hold; a failed CHECK prints its line and the
 * program exits 1. */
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
    return 0;
}
