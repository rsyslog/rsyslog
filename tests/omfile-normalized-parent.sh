#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Normalizing a valid sibling path must avoid creating redundant directories.
# Check the canonical output and absence of the unnecessary directory.
. ${srcdir:=.}/diag.sh init
mkdir -p "$RSYSLOG_DYNNAME.files"
generate_conf
add_conf '
template(name="dest" type="string" string="./'$RSYSLOG_DYNNAME'.files/redundant/../%msg:F,58:2%")
if $msg contains "msgnum:" then action(type="omfile" dynafile="dest")
'
startup
injectmsg 0 2
shutdown_when_empty
wait_shutdown
test ! -d "$RSYSLOG_DYNNAME.files/redundant" || error_exit 1
[ "$(grep -c msgnum:00000001: "$RSYSLOG_DYNNAME.files/00000001")" = 1 ] || error_exit 1
exit_test
