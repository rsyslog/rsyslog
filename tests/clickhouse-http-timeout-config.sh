#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Inspect effective action settings without a live server or timing waits.
# A default action and explicit zero must produce distinct timeout values;
# the logged effective value per action is the oracle. YAML companion:
# yaml-omclickhouse-timeout-config.sh.
. ${srcdir:=.}/diag.sh init
export RSYSLOG_DEBUG="debug nostdout"
export RSYSLOG_DEBUGLOG="$RSYSLOG_DYNNAME.debuglog"
generate_conf
add_conf '
module(load="../plugins/omclickhouse/.libs/omclickhouse")
if $msg == "unused" then {
    action(type="omclickhouse" server="127.0.0.1" port="9")
    action(type="omclickhouse" server="127.0.0.1" port="9" timeout="0")
}
'
startup
shutdown_when_empty
wait_shutdown
grep -Eq 'omclickhouse: insert timeout=30000$' "$RSYSLOG_DEBUGLOG" || error_exit 1
grep -Eq 'omclickhouse: insert timeout=0$' "$RSYSLOG_DEBUGLOG" || error_exit 1
exit_test
