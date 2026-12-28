#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Regression test for imudp listenPortFileName path handling.  The listener
# writes its bound port before privilege drop, so the oracle is an internal
# diagnostic that rejects a symlink handoff path plus an unchanged symlink
# target.
#
# rsyslogd runs in the foreground with stderr captured, because the refusal
# is emitted during config activation. After the refusal the daemon must
# either exit by itself with a nonzero status or keep running: the test waits
# until it has exited or has logged its "start" message, then stops it with
# SIGTERM. "Kept running" is proven by rsyslogd's own "exiting on signal 15"
# message, not by a liveness sample, so an instance that exits by itself
# keeps its real exit status and status 0 fails the test. All waits are
# bounded by TB_TEST_TIMEOUT or TB_TIMEOUT_STARTSTOP; an instance that does
# not finish startup or ignores SIGTERM is killed, reaped and fails the test.
. ${srcdir:=.}/diag.sh init

TARGET_FILE="${RSYSLOG_DYNNAME}.target"
PORT_FILE="${RSYSLOG_DYNNAME}.imudp_port"
printf 'must-stay-intact\n' > "$TARGET_FILE"
ln -s "$TARGET_FILE" "$PORT_FILE"

generate_conf
add_conf '
module(load="../plugins/imudp/.libs/imudp")
input(type="imudp" address="127.0.0.1" port="0" listenPortFileName="'$PORT_FILE'")
'

startup_common
set +e
# Wait for the refusal instead of giving rsyslogd a fixed three seconds:
# on a slow start the message would otherwise be missed.
../tools/rsyslogd -C -n -i"${RSYSLOG_PIDBASE}.pid" -M"$RSYSLOG_MODDIR" -f"$CONF_FILE" \
    >"${RSYSLOG_DYNNAME}.startup.log" 2>&1 &
bgpid=$!
wait_content "listenPortFileName: refusing to write to non-regular file" "${RSYSLOG_DYNNAME}.startup.log"
# Let startup finish (or the daemon exit by itself) before stopping it, so
# that an exit right after the refusal is not hidden by our SIGTERM.
started=0
deadline=$(( $(date +%s) + TB_TEST_TIMEOUT ))
while kill -0 "$bgpid" 2>/dev/null; do
    if grep -q '\] start$' "${RSYSLOG_DYNNAME}.started" 2>/dev/null; then
        started=1
        break
    fi
    if [ "$(date +%s)" -ge "$deadline" ]; then
        break
    fi
    $TESTTOOL_DIR/msleep 100
done
# Bounded stop and reap. SIGTERM fails harmlessly if the daemon is gone.
kill "$bgpid" 2>/dev/null
forced=0
polls=0
while kill -0 "$bgpid" 2>/dev/null; do
    if [ "$polls" -ge "$TB_TIMEOUT_STARTSTOP" ]; then
        kill -KILL "$bgpid" 2>/dev/null
        forced=1
        break
    fi
    $TESTTOOL_DIR/msleep 100
    polls=$((polls + 1))
done
wait "$bgpid" 2>/dev/null
rc=$?
if [ "$forced" -eq 1 ]; then
    echo "FAIL: rsyslogd did not terminate on SIGTERM, had to be killed (startup complete: $started)"
    cat "${RSYSLOG_DYNNAME}.startup.log"
    error_exit 1
fi
if grep -q 'exiting on signal 15' "${RSYSLOG_DYNNAME}.started" 2>/dev/null; then
    # still running when stopped, as with the former timeout (124)
    if [ "$started" -ne 1 ]; then
        echo "FAIL: rsyslogd did not complete startup within $TB_TEST_TIMEOUT seconds"
        cat "${RSYSLOG_DYNNAME}.startup.log"
        error_exit 1
    fi
    rc=124
fi
set -e
if [ "$rc" -eq 0 ]; then
    echo "FAIL: expected foreground rsyslogd to keep running or report an error after activation, rc=$rc"
    cat "${RSYSLOG_DYNNAME}.startup.log"
    error_exit 1
fi

printf 'must-stay-intact\n' > "${RSYSLOG_DYNNAME}.expected"
cmp_exact_file "${RSYSLOG_DYNNAME}.expected" "$TARGET_FILE"
content_check "listenPortFileName: refusing to write to non-regular file" "${RSYSLOG_DYNNAME}.startup.log"
exit_test
