#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Test debounce handling for inotify-based ratelimit policy reloads.

. ${srcdir:=.}/diag.sh init
. $srcdir/diag.sh check-inotify

# Keep unrelated parallel file activity off this directory watch.
POLICY_DIR="$PWD/${RSYSLOG_DYNNAME}.policies"
mkdir "$POLICY_DIR" || error_exit 1

export PORT_RCVR_FILE="${RSYSLOG_DYNNAME}.imudp_port"
POLICY_FILE="$POLICY_DIR/policy.yaml"
export POLICY_FILE
export SENDMESSAGES=20

cat > "$POLICY_FILE" <<'YAML'
interval: 1
burst: 1000
severity: 0
YAML

MARKER_FILE="$POLICY_DIR/marker.yaml"
write_marker() {
    printf 'interval: 1\nburst: %s\nseverity: 0\n' "$1" > "$MARKER_FILE" || error_exit 1
}
write_marker 1

generate_conf
# One imudp worker counts received packets even if the limiter drops them.
# An explicitly disabled impstats must not skip the watch test.
STATS_FILE=
if [ -f ../plugins/impstats/.libs/impstats.so ]; then
    STATS_FILE="$RSYSLOG_DYNNAME.stats"
    add_conf 'module(load="../plugins/impstats/.libs/impstats" interval="1"
                     log.syslog="off" log.file="'$STATS_FILE'")'
fi
add_conf '
global(processInternalMessages="on" internalmsg.severity="info")
ratelimit(name="debounce_marker" policy="'$MARKER_FILE'" policyWatch="on" policyWatchDebounce="600ms")
ratelimit(name="debounce_limiter" policy="'$POLICY_FILE'" policyWatch="on" policyWatchDebounce="500ms")
module(load="../plugins/imudp/.libs/imudp" batchSize="1")
input(type="imudp" address="127.0.0.1" port="0" listenPortFileName="'$PORT_RCVR_FILE'"
      ratelimit.name="debounce_limiter" ruleset="main")

template(name="outfmt" type="string" string="RECEIVED RAW: %rawmsg%\n")

ruleset(name="main") {
    action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'
startup
assign_file_content PORT_RCVR "$PORT_RCVR_FILE"

# The 100ms gaps exercise rapid edits within the 500ms debounce period.
# A slow runner can publish an intermediate policy before the last edit.
cat > "$POLICY_FILE" <<'YAML'
interval: 1
burst: 200
severity: 0
YAML
./msleep 100
cat > "$POLICY_FILE" <<'YAML'
interval: 1
burst: 100
severity: 0
YAML
./msleep 100
cat > "$POLICY_FILE" <<'YAML'
interval: 10
burst: 0
severity: 0
YAML

# The same inotify stream sees the marker after the last edit. Its longer
# debounce makes the final limiter reload due by the marker callback. Wait
# for another marker dispatch to cover both callbacks being due together,
# regardless of dispatch order. An earlier limiter log alone is ambiguous.
write_marker 2
wait_content "ratelimit: watch reloaded policy 'debounce_marker' from file" "$RSYSLOG_DYNNAME.started"
write_marker 3
count_marker_reloads() {
    grep -cF "ratelimit: watch reloaded policy 'debounce_marker' from file" "$RSYSLOG_DYNNAME.started"
}
wait_file_lines --count-function count_marker_reloads "$RSYSLOG_DYNNAME.started" 2
wait_content "ratelimit: watch reloaded policy 'debounce_limiter' from file" "$RSYSLOG_DYNNAME.started"

tcpflood -Tudp -p"$PORT_RCVR" -m "$SENDMESSAGES" -M "msgnum:blocked"
wait_content "begin to drop messages due to rate-limiting" "$RSYSLOG_DYNNAME.started"
if [ -n "$STATS_FILE" ]; then
    wait_content "origin=imudp .*msgs[.]received=20 " "$STATS_FILE"
fi
shutdown_when_empty
wait_shutdown
if [ -f "$RSYSLOG_OUT_LOG" ]; then
    check_not_present "msgnum:" "$RSYSLOG_OUT_LOG"
fi
exit_test
