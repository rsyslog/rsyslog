#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Checks that one entry of a bulk request which cannot be turned back into a
# message does not keep the other entries from being retried.
#
# The template inserts the message without JSON escaping, so a message with a
# quote gives an invalid document. Such a message is sent between 2 x 25 valid
# ones. The action queue waits until all 51 can go into one bulk request. A
# local HTTP server rejects each entry with status 429, so retryfailures="on"
# must pass each one to the retry ruleset.
#
# Oracle: the retry ruleset stores the 50 valid messages exactly once. The error
# file has one record with one entry, the invalid one. The server must see exactly
# one request with all 51 entries. This proves that the invalid entry was between
# valid ones. It also detects an error message that quotes the invalid message:
# the filter would match it, and it would be sent as the next invalid entry.
#
# yaml-omelasticsearch-retry-malformed-item.sh runs this file with USE_YAML=yes,
# which loads the module and the action from YAML.
. ${srcdir:=.}/diag.sh init
check_command_available python3
export NUMMESSAGES=50
BATCH=$((NUMMESSAGES + 1))
ERRFILE="$PWD/$RSYSLOG_DYNNAME.errfile"

$PYTHON - "$RSYSLOG_DYNNAME.port" "$RSYSLOG_DYNNAME.batches" > "$RSYSLOG_DYNNAME.server.log" 2>&1 <<'PYEOF' &
import http.server
import json
import os
import sys


class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def do_GET(self):
        self.reply(b"{}")

    def do_POST(self):
        entries = len(self.rfile.read(int(self.headers["Content-Length"])).splitlines()) // 2
        with open(sys.argv[2], "a") as f:
            f.write("entries:%d\n" % entries)
        item = {"create": {"status": 429, "error": {"type": "es_rejected_execution_exception", "reason": "full"}}}
        self.reply(json.dumps({"errors": True, "items": [item] * entries}).encode())

    def reply(self, body):
        self.send_response(200)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *args):
        pass


server = http.server.HTTPServer(("127.0.0.1", 0), Handler)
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
template(name="body" type="string" string="{\"message\":\"%msg%\"}")
template(name="bulkid" type="string" string="%msg:F,58:2%")
template(name="outfmt" type="string" string="%$!message:F,58:2%\n")
ruleset(name="failed") {
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'
if [ "${USE_YAML:-no}" = "yes" ]; then
	require_yaml_support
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
        errorfile: "$ERRFILE"
        queue.type: linkedList
        queue.dequeuebatchsize: "$BATCH"
        queue.mindequeuebatchsize: "$BATCH"
        queue.mindequeuebatchsize.timeout: "20000"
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
	       writeoperation="create" retryfailures="on" retryruleset="failed" errorfile="'$ERRFILE'"
	       queue.type="linkedList" queue.dequeuebatchsize="'$BATCH'"
	       queue.mindequeuebatchsize="'$BATCH'" queue.mindequeuebatchsize.timeout="20000")
'
fi
startup
injectmsg 0 25
injectmsg_literal '<167>Mar  1 01:00:00 172.20.245.8 tag msgnum:bad:"quote'
injectmsg 25 25
shutdown_when_empty
wait_shutdown

if [ "$(cat "$RSYSLOG_DYNNAME.batches")" != "entries:$BATCH" ]; then
	echo "FAIL: expected one bulk request with $BATCH entries, the server got:"
	cat "$RSYSLOG_DYNNAME.batches"
	error_exit 1
fi
seq_check
$PYTHON - "$ERRFILE" <<'PYEOF' || error_exit 1
import json
import sys

with open(sys.argv[1]) as f:
    records = [json.loads(line) for line in f]
if len(records) != 1:
    sys.exit("FAIL: expected one error file record, got %d" % len(records))
postdata = records[0]["request"]["postdata"]
items = records[0]["reply"]["items"]
if 'msgnum:bad:"quote' not in postdata or postdata.count("\n") != 2 or len(items) != 1:
    sys.exit("FAIL: unexpected error file record: %r" % records[0])
PYEOF
exit_test
