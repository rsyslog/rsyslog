#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# A dynamic counter name includes a newline and a tab. Wait for a stats
# cycle after incrementing it and verify the name and value occupy one
# legacy output line with each control character replaced by a space.
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
module(load="../plugins/impstats/.libs/impstats" interval="1"
       log.file="'$RSYSLOG_OUT_LOG'" log.syslog="off" bracketing="on" format="legacy")
dyn_stats(name="labels")
if $msg contains "msgnum:" then {
    set $.rc = dyn_inc("labels", "alpha\nbeta\tgamma");
}
'
startup
injectmsg 0 1
wait_queueempty
wait_for_stats_flush "$RSYSLOG_OUT_LOG"
shutdown_when_empty
wait_shutdown
content_check 'alpha beta gamma=1'
exit_test
