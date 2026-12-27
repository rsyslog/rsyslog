#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Test shared watched-file scheduling across multiple ratelimit policies.

. ${srcdir:=.}/diag.sh init
. $srcdir/diag.sh check-inotify

# Keep unrelated parallel file activity off this directory watch.
POLICY_DIR="$PWD/${RSYSLOG_DYNNAME}.policies"
mkdir "$POLICY_DIR" || error_exit 1

export PORT_A_FILE="${RSYSLOG_DYNNAME}.imudp_port_a"
export PORT_B_FILE="${RSYSLOG_DYNNAME}.imudp_port_b"
POLICY_A="$POLICY_DIR/policy-a.yaml"
export POLICY_A
POLICY_B="$POLICY_DIR/policy-b.yaml"
export POLICY_B
OUT_A="$(pwd)/${RSYSLOG_DYNNAME}.out-a.log"
export OUT_A
OUT_B="$(pwd)/${RSYSLOG_DYNNAME}.out-b.log"
export OUT_B
export SENDMESSAGES=20

cat > "$POLICY_A" <<'YAML'
interval: 1
burst: 1000
severity: 0
YAML

cat > "$POLICY_B" <<'YAML'
interval: 1
burst: 1000
severity: 0
YAML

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
ratelimit(name="watch_a" policy="'$POLICY_A'" policyWatch="on" policyWatchDebounce="200ms")
ratelimit(name="watch_b" policy="'$POLICY_B'" policyWatch="on" policyWatchDebounce="200ms")
module(load="../plugins/imudp/.libs/imudp" batchSize="1")
input(type="imudp" name="watch_a" address="127.0.0.1" port="0" listenPortFileName="'$PORT_A_FILE'"
      ratelimit.name="watch_a" ruleset="a")
input(type="imudp" name="watch_b" address="127.0.0.1" port="0" listenPortFileName="'$PORT_B_FILE'"
      ratelimit.name="watch_b" ruleset="b")

template(name="outfmt" type="string" string="RECEIVED RAW: %rawmsg%\n")

ruleset(name="a") {
    action(type="omfile" file="'$OUT_A'" template="outfmt")
}

ruleset(name="b") {
    action(type="omfile" file="'$OUT_B'" template="outfmt")
}
'

startup
assign_file_content PORT_A "$PORT_A_FILE"
assign_file_content PORT_B "$PORT_B_FILE"

tcpflood -Tudp -p"$PORT_A" -m "$SENDMESSAGES" -M "msgnum:before"
tcpflood -Tudp -p"$PORT_B" -m "$SENDMESSAGES" -M "msgnum:before"
wait_file_lines --abort-on-oversize "$OUT_A" 20 100
wait_file_lines --abort-on-oversize "$OUT_B" 20 100

cat > "$POLICY_A" <<'YAML'
interval: 10
burst: 0
severity: 0
YAML

cat > "$POLICY_B" <<'YAML'
interval: 10
burst: 0
severity: 0
YAML
wait_content "ratelimit: watch reloaded policy 'watch_a' from file" "$RSYSLOG_DYNNAME.started"
wait_content "ratelimit: watch reloaded policy 'watch_b' from file" "$RSYSLOG_DYNNAME.started"

tcpflood -Tudp -p"$PORT_A" -m "$SENDMESSAGES" -M "msgnum:blocked"
tcpflood -Tudp -p"$PORT_B" -m "$SENDMESSAGES" -M "msgnum:blocked"
wait_content "watch_a(.*begin to drop messages due to rate-limiting" "$RSYSLOG_DYNNAME.started"
wait_content "watch_b(.*begin to drop messages due to rate-limiting" "$RSYSLOG_DYNNAME.started"
if [ -n "$STATS_FILE" ]; then
    wait_content "origin=imudp .*msgs[.]received=80 " "$STATS_FILE"
fi
wait_queueempty
check_not_present "msgnum:blocked" "$OUT_A"
check_not_present "msgnum:blocked" "$OUT_B"

cat > "$POLICY_A" <<'YAML'
interval: 1
burst: 1000
severity: 0
YAML
count_a_reloads() {
    grep -cF "ratelimit: watch reloaded policy 'watch_a' from file" "$RSYSLOG_DYNNAME.started"
}
wait_file_lines --count-function count_a_reloads "$RSYSLOG_DYNNAME.started" 2

tcpflood -Tudp -p"$PORT_A" -m "$SENDMESSAGES" -M "msgnum:after"
tcpflood -Tudp -p"$PORT_B" -m "$SENDMESSAGES" -M "msgnum:still-blocked"
wait_file_lines --abort-on-oversize "$OUT_A" 40 100
if [ -n "$STATS_FILE" ]; then
    wait_content "origin=imudp .*msgs[.]received=120 " "$STATS_FILE"
fi

shutdown_when_empty
wait_shutdown
content_count_check "msgnum:before" 20 "$OUT_A"
content_count_check "msgnum:after" 20 "$OUT_A"
content_count_check "msgnum:" 40 "$OUT_A"
content_count_check "msgnum:before" 20 "$OUT_B"
content_count_check "msgnum:" 20 "$OUT_B"
exit_test
