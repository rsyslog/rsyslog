#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Verify listener-level imudp allowedSender lists that contain only hostname
# wildcards. Such entries need DNS, which imudp now resolves itself;
# formerly the decision was deferred to a main queue check that only
# consulted the (empty) legacy global list, so every sender was accepted.
#
# The "deny" listener allows *.nomatch.invalid, the "allow" listener a
# wildcard derived from the name 127.0.0.1 resolves to on this host (first
# label plus "*"); the test is skipped if there is no such name.
# Stimulus/oracle: the denied message is sent first, then the allowed ones; both
# listeners are served by the single imudp worker in socket readiness order.
# After all allowed messages arrived and the main queue is empty, the deny
# ruleset must not have created its output file, and imudp must have emitted
# its "disallowed sender" warning, as it does for IP-denied senders.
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
LOOPBACK_PATTERN="${LOOPBACK_NAME%%.*}*"
echo "using sender pattern '$LOOPBACK_PATTERN'"

export NUMMESSAGES=3
ALLOW_LOG="${RSYSLOG_DYNNAME}.allow.log"
DENY_LOG="${RSYSLOG_DYNNAME}.deny.must-not-exist"

generate_conf
add_conf '
module(load="../plugins/imudp/.libs/imudp")

input(type="imudp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.deny_port"
      allowedSender=["*.nomatch.invalid"] ruleset="deny")
input(type="imudp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.allow_port"
      allowedSender=["'$LOOPBACK_PATTERN'"] ruleset="allow")

template(name="outfmt" type="string" string="%rawmsg%\n")
ruleset(name="deny") {
	action(type="omfile" template="outfmt" file="'$DENY_LOG'")
}
ruleset(name="allow") {
	action(type="omfile" template="outfmt" file="'$ALLOW_LOG'")
}

action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
'
startup
assign_file_content DENY_PORT "${RSYSLOG_DYNNAME}.deny_port"
assign_file_content ALLOW_PORT "${RSYSLOG_DYNNAME}.allow_port"

tcpflood -Tudp -p"$DENY_PORT" -m1 -M "msgnum:modern-denied"
tcpflood -Tudp -p"$ALLOW_PORT" -m"$NUMMESSAGES" -M "msgnum:modern-allowed"
wait_file_lines "$ALLOW_LOG" "$NUMMESSAGES" 100
shutdown_when_empty
wait_shutdown

check_file_not_exists "$DENY_LOG"
content_check "imudp: UDP message from disallowed sender discarded"
exit_test
