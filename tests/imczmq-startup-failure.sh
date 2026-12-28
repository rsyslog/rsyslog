#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# An IPC endpoint with a missing parent makes imczmq fail inside runInput.
# Strict policy must exit nonzero without a crash; best-effort must stay up.
# Oracle: the bind diagnostic must appear in rsyslogd stderr (read there
# because the strict instance exits during startup). Only after it was seen
# does the observation window start: best-effort must then stay alive for
# three more seconds (the bound is the proof of continued service, so it is
# fixed and short), require-all must exit 1 within TB_TIMEOUT_STARTSTOP.
# The wait for the diagnostic is bounded by TB_TEST_TIMEOUT; without the
# diagnostic the instance is stopped, reaped and the test fails.
. ${srcdir:=.}/diag.sh init
[ -f ../contrib/imczmq/.libs/imczmq.so ] || skip_test "imczmq not built"

# Stop the instance under test if it still runs and reap it. Sets $status to
# its exit status, or to 124 if it had to be stopped.
stop_and_reap() {
	local polls=0
	if ! kill -0 "$pid" 2>/dev/null; then
		wait "$pid"
		status=$?
		return
	fi
	kill "$pid" 2>/dev/null || :
	while kill -0 "$pid" 2>/dev/null; do
		if [ "$polls" -ge "$TB_TIMEOUT_STARTSTOP" ]; then
			kill -KILL "$pid" 2>/dev/null || :
			break
		fi
		$TESTTOOL_DIR/msleep 100
		polls=$((polls + 1))
	done
	wait "$pid" 2>/dev/null || :
	status=124
}

root=$(cd .. && pwd)
modules="$root/contrib/imczmq/.libs:$root/plugins/omfile/.libs:$root/runtime/.libs"
for policy in best-effort require-all; do
	conf="$PWD/$RSYSLOG_DYNNAME.$policy.conf"
	log="$PWD/$RSYSLOG_DYNNAME.$policy.log"
	cat > "$conf" <<EOF
global(inputStartupPolicy="$policy")
module(load="imczmq")
input(type="imczmq" endpoints="ipc://$PWD/nonexistent-$RSYSLOG_DYNNAME/socket" socktype="PULL")
action(type="omfile" file="$PWD/$RSYSLOG_DYNNAME.out")
EOF
	"$root/tools/rsyslogd" -n -iNONE -f "$conf" -M "$modules" > "$log" 2>&1 &
	pid=$!
	status=0
	reaped=0
	# Require the diagnostic before the observation window starts, so a
	# slow startup can neither be mistaken for a wrong policy result nor
	# shorten the window. The process may exit right after writing the
	# diagnostic, hence the second look once it is gone.
	seen=0
	deadline=$(( $(date +%s) + TB_TEST_TIMEOUT ))
	while :; do
		if grep -Fq 'zsock_attach to' "$log"; then
			seen=1
			break
		fi
		if ! kill -0 "$pid" 2>/dev/null; then
			grep -Fq 'zsock_attach to' "$log" && seen=1
			break
		fi
		[ "$(date +%s)" -lt "$deadline" ] || break
		$TESTTOOL_DIR/msleep 100
	done
	if [ "$seen" -eq 0 ]; then
		stop_and_reap
		cat "$log"
		error_exit 1 "no imczmq startup diagnostic with policy $policy (status $status)"
	fi
	# best-effort must survive 3 seconds; require-all only has to exit,
	# so it gets the testbench start/stop bound (given in tenths of a
	# second) and still fails with 124 on a hang.
	window=3
	if [ "$policy" = require-all ]; then
		window=$(( TB_TIMEOUT_STARTSTOP / 10 ))
	fi
	for ((seconds = 0; seconds < window; seconds++)); do
		if ! kill -0 "$pid" 2>/dev/null; then
			wait "$pid"
			status=$?
			reaped=1
			break
		fi
		sleep 1
	done
	if [ "$reaped" -eq 0 ]; then
		stop_and_reap
	fi
	grep -Fq 'zsock_attach to' "$log" || error_exit 1 "missing imczmq bind diagnostic"
	if [ "$policy" = require-all ]; then
		[ "$status" -eq 1 ] || error_exit 1 "strict imczmq startup returned $status, expected 1"
	else
		[ "$status" -eq 124 ] || error_exit 1 "best-effort imczmq exited early with $status"
	fi
done
exit_test
