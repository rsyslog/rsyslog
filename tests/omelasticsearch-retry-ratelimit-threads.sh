#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Intent: all workers of an omelasticsearch action share the rate limiter that feeds
# retryruleset, so it must run in its locked mode. Without the lock, two
# workers that reduce repeated messages can release the same stored message
# twice, which aborts rsyslogd.
#
# Setup: $RepeatedMsgReduction on; an omelasticsearch bulk action with
# four queue workers and a retry ruleset that writes to a file. Stimulus: a
# threaded HTTP server rejects every item of a bulk request with status 429, so
# every worker submits all its messages to the retry ruleset. No two messages are equal, so nothing may be reduced.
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
import json
import os
import socketserver
import sys


class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def do_GET(self):
        self.reply(b"{}")

    def do_POST(self):
        lines = self.rfile.read(int(self.headers["Content-Length"])).splitlines()
        item = {"create": {"status": 429, "error": {"type": "es_rejected_execution_exception", "reason": "full"}}}
        self.reply(json.dumps({"errors": True, "items": [item] * (len(lines) // 2)}).encode())

    def reply(self, body):
        self.send_response(200)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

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
template(name="body" type="string" string="{\"message\":\"%msg%\"}")
template(name="bulkid" type="string" string="%msg:F,58:2%")
template(name="outfmt" type="string" string="%$!message:F,58:2%\n")
ruleset(name="failed") {
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'
if [ "${USE_YAML:-no}" = "yes" ]; then
	cat > "$RSYSLOG_DYNNAME.yaml" <<YAMLEOF
modules:
  - load: "../plugins/omelasticsearch/.libs/omelasticsearch"

rulesets:
  - name: send
    actions:
      - type: omelasticsearch
        server: "127.0.0.1"
        serverport: "$(cat "$RSYSLOG_DYNNAME.port")"
        template: body
        searchIndex: idx
        searchType: ""
        bulkmode: "on"
        bulkid: bulkid
        dynbulkid: "on"
        writeoperation: create
        retryfailures: "on"
        retryruleset: failed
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
module(load="../plugins/omelasticsearch/.libs/omelasticsearch")
if $msg contains "msgnum:" then
	action(type="omelasticsearch" server="127.0.0.1" serverport="'$(cat "$RSYSLOG_DYNNAME.port")'"
	       template="body" searchIndex="idx" searchType="" bulkmode="on" bulkid="bulkid" dynbulkid="on"
	       writeoperation="create" retryfailures="on" retryruleset="failed" ratelimit.interval="0"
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
