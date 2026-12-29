#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# A directory cannot be opened for appending. The next destination in
# the same batch must still receive its record once after shutdown.
. ${srcdir:=.}/diag.sh init
mkdir -p "$RSYSLOG_DYNNAME.files/00000000"
generate_conf
add_conf '
template(name="dest" type="string" string="./'$RSYSLOG_DYNNAME'.files/%msg:F,58:2%")
if $msg contains "msgnum:" then action(type="omfile" dynafile="dest")
'
startup
injectmsg 0 2
shutdown_when_empty
wait_shutdown
[ "$(grep -c msgnum:00000001: "$RSYSLOG_DYNNAME.files/00000001")" = 1 ] || error_exit 1
exit_test
