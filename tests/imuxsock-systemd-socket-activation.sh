#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Checks that imuxsock takes over a UNIX datagram socket that systemd passes in
# (socket activation) instead of creating its own, and that it leaves the
# socket file in place when it terminates, because the socket belongs to
# systemd. systemd-socket-activate plays the role of systemd: it owns the
# socket, starts rsyslogd when the first datagram arrives and hands the socket
# over as file descriptor 3 (LISTEN_FDS).
# Oracle: the message sent to the socket reaches the output file, which can only
# happen through the inherited socket, since imuxsock would otherwise fail to
# create a second socket at the same path; and the socket file still exists
# after rsyslogd has been terminated. wait_file_lines polls for the output, so
# no fixed sleep is needed.
# The input can deliver its first datagram before startup publishes the PID.
# Wait for the nonempty PID file before signaling its owner. The termination
# marker then confirms the daemon shut down cleanly.
# Skipped without systemd-socket-activate or imuxsock built with libsystemd.
# added 2026-11-28 by Rainer Gerhards with the help of AI-Agents: Claude
# This file is part of the rsyslog project, released under ASL 2.0
. ${srcdir:=.}/diag.sh init

if ! command -v systemd-socket-activate > /dev/null 2>&1; then
	echo "systemd-socket-activate not available - skipping test"
	exit 77
fi
if ! grep -q '^#define HAVE_LIBSYSTEMD 1' ../config.h; then
	echo "rsyslog was built without libsystemd - skipping test"
	exit 77
fi

sock="$(pwd)/$RSYSLOG_DYNNAME-sdsock"
generate_conf
add_conf '
module(load="../plugins/imuxsock/.libs/imuxsock" sysSock.use="off")
input(type="imuxsock" Socket="'"$sock"'")
template(name="outfmt" type="string" string="%msg%\n")
action(type="omfile" file="'"$(pwd)/$RSYSLOG_OUT_LOG"'" template="outfmt")
'

systemd-socket-activate -d -l "$sock" \
	../tools/rsyslogd -n -i"$(pwd)/$RSYSLOG_PIDBASE.pid" -f"$(pwd)/${TESTCONF_NM}.conf" -M"$RSYSLOG_MODDIR" \
	> "$RSYSLOG_DYNNAME.activate.log" 2>&1 &
activate_pid=$!
# do not leave systemd-socket-activate (and its socket) behind if the test fails
trap 'kill "$activate_pid" 2> /dev/null' EXIT

# systemd-socket-activate creates the socket before it listens; wait for it
for _ in $(seq 1 "$TB_TIMEOUT_STARTSTOP"); do
	[ -S "$sock" ] && break
	./msleep 100
done
[ -S "$sock" ] || { echo "socket $sock was not created"; kill "$activate_pid"; error_exit 1; }

./syslog_caller -m1 -u "$sock" -R '<13>sdtest: hello via systemd'
# rsyslogd chdir()s to / when started this way, so all paths given to it are absolute
wait_file_lines "$RSYSLOG_OUT_LOG" 1 100
content_check "hello via systemd"

wait_file_exists "$RSYSLOG_PIDBASE.pid"
rsyslog_pid="$(cat "$(pwd)/$RSYSLOG_PIDBASE.pid")"
kill "$rsyslog_pid"
wait_pid_termination "$rsyslog_pid"
# a crash during shutdown would also leave the socket behind, so require the
# proper-termination marker written by rsyslogd's main() before trusting it
check_proper_termination "" "$rsyslog_pid"

# the socket file is systemd's; imuxsock must not have unlinked it when it
# terminated. systemd-socket-activate is still running and keeps the file.
if [ ! -S "$sock" ]; then
	echo "imuxsock removed the socket file that belongs to systemd"
	kill "$activate_pid" 2> /dev/null
	error_exit 1
fi
kill "$activate_pid" 2> /dev/null
wait "$activate_pid" 2> /dev/null
exit_test
