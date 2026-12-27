#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Verify impstats reports omfwd TCP byte counters after forwarding a complete
# message sequence. The oracle is both a non-zero bytes.sent statistic and the
# received 0..9999 sequence. The receiver readiness wait avoids startup loss
# that would make the counter check ambiguous.
# Added 2021-02-11 by rgerhards. Released under ASL 2.0.
. ${srcdir:=.}/diag.sh init
generate_conf
start_minitcpsrvr "$RSYSLOG_OUT_LOG" 1
export STATSFILE="$RSYSLOG_DYNNAME.stats"
add_conf '
$MainMsgQueueTimeoutShutdown 10000


module(load="../plugins/impstats/.libs/impstats" log.file="'$STATSFILE'"
	interval="1" ruleset="stats")

ruleset(name="stats") {
	stop # nothing to do here
}

template(name="outfmt" type="string" string="%msg:F,58:2%\n")
module(load="builtin:omfwd" template="outfmt")

if $msg contains "msgnum:" then
	action(type="omfwd" target="127.0.0.1" port="'"$MINITCPSRVR_PORT1"'" protocol="tcp")
'

# now do the usual run
startup
# 10000 messages should be enough
injectmsg 0 10000
# Let impstats sample the active sender before stopping the daemon.
bytes_sent='TCP-.*origin=omfwd .*bytes.sent=[1-9][0-9][0-9]'
wait_content "$bytes_sent" "$STATSFILE"
shutdown_when_empty
wait_shutdown
wait_minitcpsrvrs

cat -n $STATSFILE
# check pstats - that's our prime test target
content_check --regex "$bytes_sent" "$STATSFILE"

# do a bonus test while we are at it (just make sure we actually sent data)
seq_check 0 9999
exit_test
