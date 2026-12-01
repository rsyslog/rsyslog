#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Verify legacy "$AllowedSender UDP" hostname wildcards on an imudp input
# that has ratelimit.interval set. The ratelimiter resolves fromhost in the
# input thread, which replaces the stored sender address. Regression test:
# the former deferred main queue ACL check then used the resolved fromhost
# property as a socket address (heap over-read, ASan: heap-buffer-overflow
# in dnscache addEntry via preprocessBatch); in non-ASan builds the lookup
# failed and the message was delivered without any ACL check.
#
# The matching wildcard is derived from the name 127.0.0.1 resolves to on
# this host (first label plus "*"); the test is skipped if there is no name.
# Phase 1 (non-matching wildcard): one message to the restricted listener,
# then a marker to a second listener whose listener-level allowedSender
# permits 127.0.0.1. Both are served by the single imudp worker in socket
# readiness order. Oracle: after the marker arrived and the main queue is
# empty, the restricted listener's output file must not exist.
# Phase 2 (matching wildcard): NUMMESSAGES messages. Oracle: all arrive
# (wait_file_lines) and each carries the sender's resolved name as fromhost.
# This file is part of the rsyslog project, released under ASL 2.0
. ${srcdir:=.}/diag.sh init
require_plugin imudp

if ! command -v getent >/dev/null 2>&1; then
	echo "getent not available, cannot determine loopback host name - skipping"
	skip_test
fi
LOOPBACK_NAME=$(getent hosts 127.0.0.1 | awk '{print $2; exit}')
if [ -z "$LOOPBACK_NAME" ]; then
	echo "127.0.0.1 has no host name - skipping"
	skip_test
fi
LOOPBACK_LABEL="${LOOPBACK_NAME%%.*}"
LOOPBACK_PATTERN="${LOOPBACK_LABEL}*"
echo "using sender pattern '$LOOPBACK_PATTERN'"

export NUMMESSAGES=3
DENY_LOG="${RSYSLOG_DYNNAME}.deny.must-not-exist"
MARKER_LOG="${RSYSLOG_DYNNAME}.marker.log"
ALLOW_LOG="${RSYSLOG_DYNNAME}.allow.log"

# $1: allowed sender pattern, $2: output file of the restricted listener
make_conf() {
	generate_conf
	add_conf '
module(load="../plugins/imudp/.libs/imudp")
$AllowedSender UDP, '$1'

input(type="imudp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.acl_port"
      ratelimit.interval="10" ratelimit.burst="1000" ruleset="acl")
input(type="imudp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.marker_port"
      allowedSender=["127.0.0.1"] ruleset="marker")

template(name="outfmt" type="string" string="fromhost=%fromhost%|%rawmsg%\n")
ruleset(name="acl") {
	action(type="omfile" template="outfmt" file="'$2'")
}
ruleset(name="marker") {
	action(type="omfile" template="outfmt" file="'$MARKER_LOG'")
}
'
}

echo "### phase 1: non-matching hostname wildcard"
make_conf "*.nomatch.invalid" "$DENY_LOG"
startup
assign_file_content ACL_PORT "${RSYSLOG_DYNNAME}.acl_port"
assign_file_content MARKER_PORT "${RSYSLOG_DYNNAME}.marker_port"
tcpflood -Tudp -p"$ACL_PORT" -m1 -M "msgnum:ratelimit-denied"
tcpflood -Tudp -p"$MARKER_PORT" -m1 -M "msgnum:marker"
wait_content "msgnum:marker" "$MARKER_LOG"
shutdown_when_empty
wait_shutdown
check_file_not_exists "$DENY_LOG"

echo "### phase 2: matching hostname wildcard"
rm -f "${RSYSLOG_DYNNAME}.acl_port" "${RSYSLOG_DYNNAME}.marker_port"
make_conf "$LOOPBACK_PATTERN" "$ALLOW_LOG"
startup
assign_file_content ACL_PORT "${RSYSLOG_DYNNAME}.acl_port"
tcpflood -Tudp -p"$ACL_PORT" -m"$NUMMESSAGES" -M "msgnum:ratelimit-allowed"
wait_file_lines "$ALLOW_LOG" "$NUMMESSAGES" 100
shutdown_when_empty
wait_shutdown

count=$(grep -c -i -E "^fromhost=${LOOPBACK_LABEL}[^|]*\|msgnum:ratelimit-allowed" "$ALLOW_LOG")
if [ "$count" != "$NUMMESSAGES" ]; then
	echo "FAIL: expected $NUMMESSAGES messages with fromhost '${LOOPBACK_LABEL}...', found $count"
	cat -n "$ALLOW_LOG"
	error_exit 1
fi
exit_test
