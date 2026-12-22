/* SPDX-License-Identifier: Apache-2.0 */
#ifndef RSYSLOG_SOLARIS_BACKEND_H
#define RSYSLOG_SOLARIS_BACKEND_H

#include <poll.h>
#include "rsyslog.h"

rsRetVal sun_openklog(char *name);
rsRetVal sun_open_door(void);
void sun_delete_doorfiles(void);

extern struct pollfd sun_Pfd;

#endif
