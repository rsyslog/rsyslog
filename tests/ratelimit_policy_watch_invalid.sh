#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Test watched ratelimit reload failure keeps the previous active policy.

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
add_conf '
global(processInternalMessages="on" internalmsg.severity="info")
ratelimit(name="watch_invalid" policy="'$POLICY_FILE'" policyWatch="on" policyWatchDebounce="200ms")
module(load="../plugins/imudp/.libs/imudp" batchSize="1")
input(type="imudp" address="127.0.0.1" port="0" listenPortFileName="'$PORT_RCVR_FILE'"
      ratelimit.name="watch_invalid" ruleset="main")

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
interval: "unterminated
YAML
wait_content "ratelimit: watch failed to reload policy 'watch_invalid' from file" "$RSYSLOG_DYNNAME.started"

tcpflood -Tudp -p"$PORT_RCVR" -m "$SENDMESSAGES" -M "msgnum:after"
wait_file_lines --abort-on-oversize "$RSYSLOG_OUT_LOG" 40 100

shutdown_when_empty
wait_shutdown
content_count_check "msgnum:before" 20
content_count_check "msgnum:after" 20
content_count_check "msgnum:" 40
exit_test
