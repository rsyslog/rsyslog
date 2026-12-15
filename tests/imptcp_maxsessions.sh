#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Developed by Adiscon GmbH for the rsyslog testbench.
# Licensed under the Apache License, Version 2.0. See COPYING.ASL20.
#
# imptcp must enforce its maxsessions limit (added 2010-08-10 by Rgerhards).
# Setup: LIMIT sessions are opened and held by a background tcpflood, each
# sending one message. Then EXTRA further connections are attempted; imptcp must
# refuse every one of them and log the "too many tcp sessions" error.
# Oracle: (1) the held sessions' LIMIT messages arrive, (2) the internal
# message log holds exactly EXTRA refusal messages (polled with a bounded
# wait, an overshoot fails immediately), and (3) after shutdown the output
# is the sequence 0..LIMIT-1 (seq_check), i.e. refused sessions delivered nothing.
. ${srcdir:=.}/diag.sh init
skip_platform "FreeBSD"  "This test currently does not work on FreeBSD"
export NUMMESSAGES=500

LIMIT=10
EXTRA=10
REFUSAL_TEXT='too many tcp sessions - dropping incoming request'
internal_log="${RSYSLOG_DYNNAME}.started"
holder_pid=

stop_holder() {
	[ -n "$holder_pid" ] || return 0
	kill "$holder_pid" 2> /dev/null
	wait "$holder_pid" 2> /dev/null
	holder_pid=
}
test_error_exit_handler() { stop_holder; }

refusals_logged() {
	[ -f "$internal_log" ] || { echo 0; return; }
	grep -cF -- "$REFUSAL_TEXT" "$internal_log"
}

# poll until exactly EXTRA refusals are logged; fail on overshoot or timeout
await_refusals() {
	local tries=0 seen
	while [ $tries -lt 20 ]; do
		seen=$(refusals_logged)
		[ "$seen" -eq $EXTRA ] && return 0
		[ "$seen" -gt $EXTRA ] && break
		$TESTTOOL_DIR/msleep 1000
		tries=$((tries + 1))
	done
	echo "FAIL: expected exactly $EXTRA refused sessions, saw $(refusals_logged)"
	[ -f "$internal_log" ] && cat "$internal_log"
	return 1
}

generate_conf
add_conf '
$MaxMessageSize 10k

module(load="../plugins/imptcp/.libs/imptcp" maxsessions="'$LIMIT'")
input(type="imptcp" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port")

template(name="outfmt" type="string" string="%msg:F,58:2%\n")
if $msg contains "msgnum:" then {
	action(type="omfile" file=`echo $RSYSLOG_OUT_LOG` template="outfmt")
}

$OMFileFlushInterval 2
$OMFileIOBufferSize 256k
'
startup

# occupy all permitted sessions and keep them open (-K0: do not close)
./tcpflood -p"$TCPFLOOD_PORT" -c$LIMIT -m$LIMIT -P129 -K0 &
holder_pid=$!
wait_file_lines --abort-on-oversize "$RSYSLOG_OUT_LOG" $LIMIT

# every additional connection must now be refused
tcpflood -c$EXTRA -m$EXTRA -i$LIMIT -P129 -A
echo "NOTE: 'CLOSED REMOTELY' messages from tcpflood are expected here"
await_refusals || error_exit 1

# refused sessions must not have delivered any message
wait_file_lines --abort-on-oversize "$RSYSLOG_OUT_LOG" $LIMIT 2
stop_holder
shutdown_when_empty
wait_shutdown
if [ "$(refusals_logged)" -ne $EXTRA ]; then
	echo "FAIL: expected exactly $EXTRA refused sessions after shutdown, saw $(refusals_logged)"
	[ -f "$internal_log" ] && cat "$internal_log"
	error_exit 1
fi
seq_check 0 $((LIMIT - 1))
exit_test
