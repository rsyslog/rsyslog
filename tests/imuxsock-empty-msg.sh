#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Regression test: the local log socket applies a rate limiter with a severity
# threshold by default, so ratelimitMsg() parses a message early when the
# socket parser could not handle it. A datagram that holds only a line feed is
# empty after sanitizing and fails this early parse. The rate limiter reports
# it as consumed (RS_RET_DISCARDMSG) and must release the message object.
#
# Stimulus: 300 such datagrams, then one normal message on the same socket.
# Functional oracle: only the normal message is stored (it is the last one in
# the socket, so all others were processed before) and rsyslogd shuts down
# cleanly. Leak oracle: this test alone does not see a leak; the -vg variant
# fails if valgrind finds lost message objects.
# yaml-imuxsock-empty-msg.sh runs the same with the YAML frontend.
. ${srcdir:=.}/diag.sh init
require_plugin imuxsock
check_command_available python3
generate_conf
if [ "${USE_YAML:-no}" = "yes" ]; then
	cat > "$RSYSLOG_DYNNAME.yaml" <<YAMLEOF
modules:
  - load: "../plugins/imuxsock/.libs/imuxsock"
    sysSock.use: "off"

inputs:
  - type: imuxsock
    socket: "$RSYSLOG_DYNNAME.sock"
    ruleset: rs

templates:
  - name: outfmt
    type: string
    string: "%msg%\\n"

rulesets:
  - name: rs
    actions:
      - type: omfile
        file: "$RSYSLOG_OUT_LOG"
        template: outfmt
YAMLEOF
	add_conf '
include(file="'$RSYSLOG_DYNNAME'.yaml")
'
else
	add_conf '
module(load="../plugins/imuxsock/.libs/imuxsock" sysSock.use="off")
input(type="imuxsock" socket="'$RSYSLOG_DYNNAME'.sock" ruleset="rs")
template(name="outfmt" type="string" string="%msg%\n")
ruleset(name="rs") {
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'
fi
startup
$PYTHON - "$RSYSLOG_DYNNAME.sock" <<'PYEOF' || error_exit 1
import socket
import sys
s = socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM)
s.connect(sys.argv[1])
for _ in range(300):
    s.send(b"\n")
s.send(b"<13>Dec 26 10:00:00 tag: end-marker")
PYEOF
wait_file_lines "$RSYSLOG_OUT_LOG" 1
shutdown_when_empty
wait_shutdown
export EXPECTED=" end-marker"
cmp_exact
exit_test
