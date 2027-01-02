#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# added 2025-07-18 by Codex, released under ASL 2.0
# Verify that pmrfc3164 headerless.drop="on" discards headerless messages:
# they must reach the headerless error file but not the ruleset action, while
# regular messages pass. The parser reports the drop via its return code, so
# this also checks that the main queue consumer does not execute messages it
# marked as discarded.
# The error file that rsyslog creates must have mode 0600 even with umask 022.
# Wait for it to open before renaming it. Its replacement is created here in
# advance, with one line and mode 0640: after HUP, rsyslog must append the
# second dropped line to it and keep its content and mode.
. ${srcdir:=.}/diag.sh init
umask 022

check_mode() {
    mode=$(ls -l "$1" | cut -c1-10)
    if [ "$mode" != "$2" ]; then
        echo "FAIL: $1 has mode $mode, expected $2"
        error_exit 1
    fi
}

generate_conf
add_conf '
module(load="../plugins/imtcp/.libs/imtcp")
input(type="imtcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port" ruleset="input")
parser(name="p3164" type="pmrfc3164"
  detect.headerless="on" headerless.errorfile="'$RSYSLOG_OUT_LOG'.err"
  headerless.drop="on")

ruleset(name="input" parser="p3164") {
    action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
}
'

startup

tcpflood -p $TCPFLOOD_PORT -m1 -M "\"this is not syslog\""
# The stream is buffered until HUP closes it. Bound the wait for creation.
for ((i = 0; i < TB_TIMEOUT_STARTSTOP; ++i)); do
    [ -f "$RSYSLOG_OUT_LOG.err" ] && break
    "$TESTTOOL_DIR/msleep" 100
done
mv "$RSYSLOG_OUT_LOG.err" "$RSYSLOG_OUT_LOG.old" || error_exit 1
echo 'existing line' > "$RSYSLOG_OUT_LOG.err"
chmod 640 "$RSYSLOG_OUT_LOG.err"
issue_HUP
tcpflood -p $TCPFLOOD_PORT -m1 -M "\"second headerless line\""
tcpflood -p $TCPFLOOD_PORT -m1 -M "\"<13>Oct 11 22:14:15 host tag: normal\""

shutdown_when_empty
wait_shutdown

check_not_present 'this is not syslog'
content_check 'normal'
content_check 'this is not syslog' "$RSYSLOG_OUT_LOG.old"
check_not_present 'second headerless line'
content_check 'existing line' "$RSYSLOG_OUT_LOG.err"
content_check 'second headerless line' "$RSYSLOG_OUT_LOG.err"
check_mode "$RSYSLOG_OUT_LOG.old" "-rw-------"
check_mode "$RSYSLOG_OUT_LOG.err" "-rw-r-----"
exit_test
