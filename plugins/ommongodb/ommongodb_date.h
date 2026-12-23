/* SPDX-License-Identifier: Apache-2.0 */
/* Licensed under the Apache License, Version 2.0. See COPYING.ASL20. */

#ifndef OMMONGODB_DATE_H
#define OMMONGODB_DATE_H

#include <stdint.h>

int ommongodbParseIsoDateMs(const char *date, int64_t *timestampMs);

#endif
