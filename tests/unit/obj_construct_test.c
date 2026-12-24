/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Verify the error contract of BEGINobjConstruct()/ENDobjConstruct(): an
 * error in the constructor body must reach the caller of Construct(), and
 * the caller's pointer must stay untouched. On success the object must be
 * handed over. A class with a controllable failure serves as the subject.
 * That a failed object is freed is covered by leak-checking builds.
 */
#include "config.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#include "rsyslog.h"
#include "obj.h"

typedef struct probe_s {
    BEGINobjInstance
        ;
        int initialized;
} probe_t;

/* the constructor macros store the class info; this class is not registered */
static objInfo_t *pObjInfoOBJ = NULL;

static rsRetVal init_result = RS_RET_OK;

PROTOTYPEobjConstruct(probe);

BEGINobjConstruct(probe)
    CHKiRet(init_result);
    pThis->initialized = 1;
finalize_it:
ENDobjConstruct(probe)

#define CHECK(condition)                                                                    \
    do {                                                                                    \
        if (!(condition)) {                                                                 \
            fprintf(stderr, "CHECK failed at %s:%d: %s\n", __FILE__, __LINE__, #condition); \
            return 1;                                                                       \
        }                                                                                   \
    } while (0)

int main(void) {
    probe_t *probe = NULL;

    init_result = RS_RET_OUT_OF_MEMORY;
    CHECK(probeConstruct(&probe) == RS_RET_OUT_OF_MEMORY);
    CHECK(probe == NULL);

    init_result = RS_RET_OK;
    CHECK(probeConstruct(&probe) == RS_RET_OK);
    CHECK(probe != NULL);
    CHECK(probe->initialized == 1);
    free(probe);
    return 0;
}
