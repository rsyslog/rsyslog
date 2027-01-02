#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This test injects an imptcp session epoll_ctl(ADD) failure after startup.
# The oracle is twofold: rsyslog must log the forced accept failure, proving the
# post-accept error path ran, and then shut down cleanly without walking a
# dangling session list entry left by that failure. Exercise imdiag while
# armed and require the specific imptcp ADD error as well as the accept log.
. ${srcdir:=.}/diag.sh init
platform="$(uname)"
if [ "$platform" != "Linux" ]; then
	echo "platform is \"$platform\" - test requires Linux epoll and LD_PRELOAD support"
	skip_test
fi
skip_ASAN "LD_PRELOAD conflicts with ASan runtime load order"
require_plugin imptcp

export NUMMESSAGES=1
export RSYSLOG_TEST_EPOLL_CTL_FAIL_MARKER="${RSYSLOG_DYNNAME}.fail-session-epoll"
export RSYSLOG_PRELOAD=.libs/liboverride_epoll_ctl.so
STARTED_LOG="${RSYSLOG_DYNNAME}.started"
EXPECTED_STR="imptcp: failed to fully accept session"

test_error_exit_handler()
{
	rm -f "$RSYSLOG_TEST_EPOLL_CTL_FAIL_MARKER"
}

generate_conf
add_conf '
module(load="../plugins/imptcp/.libs/imptcp")
input(type="imptcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port")
action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
'
startup

printf '%s\n' "$TCPFLOOD_PORT" > "$RSYSLOG_TEST_EPOLL_CTL_FAIL_MARKER" || error_exit 1
# A connection to imdiag must leave the one-shot failure armed.
wait_queueempty
[ -f "$RSYSLOG_TEST_EPOLL_CTL_FAIL_MARKER" ] || error_exit 1
tcpflood -c1 -m1 -P129 -A
wait_content "imptcp: os error during epoll ADD for socket" "$STARTED_LOG"
wait_content "$EXPECTED_STR" "$STARTED_LOG"
check_file_not_exists "$RSYSLOG_TEST_EPOLL_CTL_FAIL_MARKER"
shutdown_when_empty
wait_shutdown
if grep -Fq 'epoll_ctl failed on fd' "$STARTED_LOG"; then
    echo "FAIL: an unrelated tcpsrv socket failed registration"
    error_exit 1
fi
exit_test
