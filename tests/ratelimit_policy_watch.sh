#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Test inotify-based reload of external rate limit policies, including
# rename-based atomic replacement.

. ${srcdir:=.}/diag.sh init
. $srcdir/diag.sh check-inotify

# Keep unrelated parallel file activity off this directory watch.
POLICY_DIR="$PWD/${RSYSLOG_DYNNAME}.policies"
mkdir "$POLICY_DIR" || error_exit 1

export PORT_RCVR_FILE="${RSYSLOG_DYNNAME}.imudp_port"
POLICY_FILE="$POLICY_DIR/policy.yaml"
export POLICY_FILE
POLICY_TMP="$POLICY_DIR/policy.tmp.yaml"
export POLICY_TMP
export SENDMESSAGES=20

cat > "$POLICY_FILE" <<'YAML'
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
ratelimit(name="watch_limiter" policy="'$POLICY_FILE'" policyWatch="on" policyWatchDebounce="200ms")
module(load="../plugins/imudp/.libs/imudp" batchSize="1")
input(type="imudp" address="127.0.0.1" port="0" listenPortFileName="'$PORT_RCVR_FILE'"
      ratelimit.name="watch_limiter" ruleset="main")

template(name="outfmt" type="string" string="RECEIVED RAW: %rawmsg%\n")

ruleset(name="main") {
    action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'
startup
assign_file_content PORT_RCVR "$PORT_RCVR_FILE"

tcpflood -Tudp -p"$PORT_RCVR" -m "$SENDMESSAGES" -M "msgnum:before"
wait_file_lines --abort-on-oversize "$RSYSLOG_OUT_LOG" 20 100

cat > "$POLICY_FILE" <<'YAML'
interval: 10
burst: 0
severity: 0
YAML
wait_content "ratelimit: watch reloaded policy 'watch_limiter' from file" "$RSYSLOG_DYNNAME.started"

tcpflood -Tudp -p"$PORT_RCVR" -m "$SENDMESSAGES" -M "msgnum:blocked"
wait_content "begin to drop messages due to rate-limiting" "$RSYSLOG_DYNNAME.started"
if [ -n "$STATS_FILE" ]; then
    wait_content "origin=imudp .*msgs[.]received=40 " "$STATS_FILE"
fi
wait_queueempty
check_not_present "msgnum:blocked" "$RSYSLOG_OUT_LOG"

cat > "$POLICY_TMP" <<'YAML'
interval: 1
burst: 1000
severity: 0
YAML
mv -f "$POLICY_TMP" "$POLICY_FILE" || error_exit 1
count_reloads() {
    grep -cF "ratelimit: watch reloaded policy 'watch_limiter' from file" "$RSYSLOG_DYNNAME.started"
}
wait_file_lines --count-function count_reloads "$RSYSLOG_DYNNAME.started" 2

tcpflood -Tudp -p"$PORT_RCVR" -m "$SENDMESSAGES" -M "msgnum:after"
wait_file_lines --abort-on-oversize "$RSYSLOG_OUT_LOG" 40 100

shutdown_when_empty
wait_shutdown
content_count_check "msgnum:before" 20
content_count_check "msgnum:after" 20
content_count_check "msgnum:" 40
exit_test
