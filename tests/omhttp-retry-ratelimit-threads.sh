#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Intent: all workers of an omhttp action share the rate limiter that feeds
# retry.ruleset, so it must run in its locked mode. Without the lock, two
# workers that reduce repeated messages can release the same stored message
# twice, which aborts rsyslogd.
#
# Setup: $RepeatedMsgReduction on; an omhttp action with four queue workers
# and a retry ruleset that writes to a file. Stimulus: a threaded HTTP server
# answers every batch with 500, so every worker submits all its messages to
# the retry ruleset. No two messages are equal, so nothing may be reduced.
# Oracle: every number is stored exactly once and rsyslogd shuts down cleanly.
# The message count limit is off, because it would drop part of the load.
# A race is not certain for a single batch; the load is large enough that
# repeated runs of the unfixed code all failed. With the lock the result does
# not depend on timing.
# The yaml- companion sets USE_YAML=yes to load module and action from YAML.
. ${srcdir:=.}/diag.sh init
check_command_available python3
export NUMMESSAGES=${NUMMESSAGES:-60000}
export QUEUE_EMPTY_CHECK_FUNC=wait_file_lines

$PYTHON - "$RSYSLOG_DYNNAME.port" > "$RSYSLOG_DYNNAME.server.log" 2>&1 <<'PYEOF' &
import http.server
import os
import socketserver
import sys


class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def do_GET(self):
        self.reply(200)

    def do_POST(self):
        self.rfile.read(int(self.headers["Content-Length"]))
        self.reply(500)

    def reply(self, code):
        self.send_response(code)
        self.send_header("Content-Length", "0")
        self.end_headers()

    def log_message(self, *args):
        pass


# http.server.ThreadingHTTPServer needs Python 3.7; CentOS 8 has 3.6
class ThreadingServer(socketserver.ThreadingMixIn, http.server.HTTPServer):
    daemon_threads = True


server = ThreadingServer(("127.0.0.1", 0), Handler)
with open(sys.argv[1] + ".tmp", "w") as f:
    f.write(str(server.server_port))
os.rename(sys.argv[1] + ".tmp", sys.argv[1])
server.serve_forever()
PYEOF
SERVER_PID=$!
trap 'kill "$SERVER_PID" 2>/dev/null' EXIT
wait_file_exists "$RSYSLOG_DYNNAME.port"

generate_conf
add_conf '
$RepeatedMsgReduction on
template(name="body" type="string" string="%msg%")
template(name="outfmt" type="string" string="%msg:F,58:2%\n")
ruleset(name="failed") {
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'
if [ "${USE_YAML:-no}" = "yes" ]; then
	cat > "$RSYSLOG_DYNNAME.yaml" <<YAMLEOF
modules:
  - load: "../contrib/omhttp/.libs/omhttp"

rulesets:
  - name: send
    actions:
      - type: omhttp
        server: "127.0.0.1"
        serverport: "$(cat "$RSYSLOG_DYNNAME.port")"
        usehttps: "off"
        restpath: post
        template: body
        batch: "on"
        batch.format: newline
        batch.maxsize: "50"
        httpretrycodes: ["500"]
        retry: "on"
        retry.ruleset: failed
        ratelimit.interval: "0"
        queue.type: linkedList
        queue.size: "100000"
        queue.workerthreads: "4"
        queue.workerthreadminimummessages: "100"
        queue.dequeuebatchsize: "200"
YAMLEOF
	add_conf '
include(file="'$RSYSLOG_DYNNAME'.yaml")
if $msg contains "msgnum:" then call send
'
else
	add_conf '
module(load="../contrib/omhttp/.libs/omhttp")
if $msg contains "msgnum:" then
	action(type="omhttp" server="127.0.0.1" serverport="'$(cat "$RSYSLOG_DYNNAME.port")'" usehttps="off"
	       restpath="post" template="body" batch="on" batch.format="newline" batch.maxsize="50"
	       httpretrycodes=["500"] retry="on" retry.ruleset="failed" ratelimit.interval="0"
	       queue.type="linkedList" queue.size="100000" queue.workerthreads="4"
	       queue.workerthreadminimummessages="100" queue.dequeuebatchsize="200")
'
fi
startup
injectmsg
shutdown_when_empty
wait_shutdown
seq_check
exit_test
