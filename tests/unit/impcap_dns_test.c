/* SPDX-License-Identifier: Apache-2.0 */
/* Regression unit test for ANT-2026-0E4ROC62: impcap expands at most 16 DNS
 * questions per record into DNS_Names, while DNS_QDCOUNT keeps the count
 * from the header. Exercises an ordinary lookup and both sides of the limit.
 * Oracle: for 1, 16 and 17 questions, DNS_QDCOUNT equals the wire count and
 * DNS_Names holds min(count, 16) entries; otherwise the program exits 1. */
#include "config.h"
#include <stdlib.h>
#include <string.h>
#include "contrib/impcap/parsers.h"

int Debug = 0;
void r_dbgprintf(const char *srcname, const char *fmt, ...) {
    (void)srcname;
    (void)fmt;
}

static int checkCount(unsigned int count, int expected) {
    _Alignas(unsigned short) unsigned char data[12 + 17 * 8] = {0};
    data[5] = count;
    for (unsigned int i = 0; i < count; ++i) {
        const unsigned char question[8] = {2, 'd', 'e', 0, 0, 1, 0, 1};
        memcpy(data + 12 + i * 8, question, 8);
    }
    struct json_object *obj = json_object_new_object();
    data_ret_t *result = dns_parse(data, 12 + count * 8, obj);
    struct json_object *names = NULL, *reported = NULL;
    const int ok = result && fjson_object_object_get_ex(obj, "DNS_QDCOUNT", &reported) &&
                   json_object_get_int(reported) == (int)count &&
                   fjson_object_object_get_ex(obj, "DNS_Names", &names) &&
                   (int)json_object_array_length(names) == expected;
    free(result);
    json_object_put(obj);
    return ok;
}

int main(void) {
    return checkCount(1, 1) && checkCount(16, 16) && checkCount(17, 16) ? 0 : 1;
}

#include "../../contrib/impcap/dns_parser.c"
