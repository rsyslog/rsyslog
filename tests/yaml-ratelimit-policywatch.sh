#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Test YAML ratelimit object policyWatch/policyWatchDebounce parsing and reload.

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
include(file="'${RSYSLOG_DYNNAME}'.yaml")
module(load="../plugins/imudp/.libs/imudp" batchSize="1")
input(type="imudp" address="127.0.0.1" port="0" listenPortFileName="'$PORT_RCVR_FILE'"
      ratelimit.name="yaml_watch" ruleset="main")
'

cat > "${RSYSLOG_DYNNAME}.yaml" <<'YAMLEOF'
ratelimits:
  - name: yaml_watch
    policy: "${POLICY_FILE}"
    policyWatch: on
    policyWatchDebounce: 200ms

templates:
  - name: outfmt
    type: string
    string: "RECEIVED RAW: %rawmsg%\n"

rulesets:
  - name: main
    script: |
      action(type="omfile" file="${RSYSLOG_OUT_LOG}" template="outfmt")
YAMLEOF

sed -i \
    -e "s|\${POLICY_FILE}|${POLICY_FILE}|g" \
    -e "s|\${RSYSLOG_OUT_LOG}|${RSYSLOG_OUT_LOG}|g" \
    "${RSYSLOG_DYNNAME}.yaml"

startup
assign_file_content PORT_RCVR "$PORT_RCVR_FILE"

tcpflood -Tudp -p"$PORT_RCVR" -m "$SENDMESSAGES" -M "msgnum:before"
wait_file_lines --abort-on-oversize "$RSYSLOG_OUT_LOG" 20 100

cat > "$POLICY_FILE" <<'YAML'
interval: 10
burst: 0
severity: 0
YAML
wait_content "ratelimit: watch reloaded policy 'yaml_watch' from file" "$RSYSLOG_DYNNAME.started"

tcpflood -Tudp -p"$PORT_RCVR" -m "$SENDMESSAGES" -M "msgnum:blocked"
wait_content "begin to drop messages due to rate-limiting" "$RSYSLOG_DYNNAME.started"
if [ -n "$STATS_FILE" ]; then
    wait_content "origin=imudp .*msgs[.]received=40 " "$STATS_FILE"
fi

shutdown_when_empty
wait_shutdown
content_count_check "msgnum:before" 20
content_count_check "msgnum:" 20
exit_test
