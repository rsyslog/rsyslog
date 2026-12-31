#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# Verifies that imudp can listen on an address that does not exist on the
# host when ipfreebind is enabled (Linux IP_FREEBIND), and that the mode
# with logging reports it. 192.0.2.1 is in TEST-NET-1 (RFC 5737) and is
# never assigned to a local interface, so a plain bind() fails with
# EADDRNOTAVAIL and only the IP_FREEBIND retry can succeed.
# Oracle, enabled mode: the warning "bound address 192.0.2.1 IP free" must
# appear in the output file. wait_content polls for it (the warning travels
# through the main queue, so it can arrive after startup returns), and
# shutdown only starts afterwards so the queued message cannot be discarded.
# Oracle, disabled mode (ipfreebind="0"): the same non-local bind must fail,
# which imudp reports with "Could not create udp listener"; the "IP free"
# warning must not appear. This proves the retry is really gated by the mode.
# Port 0 is used because the address, not the port, decides success.
# Skipped where IP_FREEBIND does not exist (non-Linux systems).
# added 2026-11-28 by Rainer Gerhards with the help of AI-Agents: Claude
# This file is part of the rsyslog project, released under ASL 2.0
. ${srcdir:=.}/diag.sh init
if [ "$(uname)" != "Linux" ]; then
	echo "IP_FREEBIND is Linux-specific - skipping test"
	exit 77
fi
export NUMMESSAGES=1
generate_conf
add_conf '
module(load="../plugins/imudp/.libs/imudp")
input(type="imudp" address="192.0.2.1" port="0" ipfreebind="2")
action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
'
startup
wait_content "bound address 192\\.0\\.2\\.1 IP free"
shutdown_immediate
wait_shutdown

# disabled mode: run a second, validation-free daemon directly and watch stderr
root=$(cd .. && pwd)
cat > "$RSYSLOG_DYNNAME.off.conf" <<CONF_EOF
module(load="../plugins/imudp/.libs/imudp")
input(type="imudp" address="192.0.2.1" port="0" ipfreebind="0")
action(type="omfile" file="$RSYSLOG_DYNNAME.off.out")
CONF_EOF
../tools/rsyslogd -n -iNONE -f"$RSYSLOG_DYNNAME.off.conf" \
	-M"$root/plugins/imudp/.libs:$root/plugins/omfile/.libs:$root/runtime/.libs" \
	> "$RSYSLOG_DYNNAME.off.log" 2>&1 &
off_pid=$!
for ((i = 0; i < TB_TIMEOUT_STARTSTOP; i++)); do
	grep -q "Could not create udp listener" "$RSYSLOG_DYNNAME.off.log" && break
	./msleep 100
done
kill "$off_pid" 2> /dev/null
wait "$off_pid" 2> /dev/null
content_check "Could not create udp listener" "$RSYSLOG_DYNNAME.off.log"
if grep -q "IP free" "$RSYSLOG_DYNNAME.off.log"; then
	echo "FAIL: ipfreebind=0 must not use IP_FREEBIND"
	error_exit 1
fi
exit_test
