#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Regression test for omelasticsearch non-bulk request URL encoding and
# for the failure semantics of a rejected dynamic value.
# In non-bulk mode, dynamic template values are percent-encoded before
# they are placed in the request URL, while static configuration values
# are used unchanged. The oracle is the set of request paths captured
# by a local HTTP endpoint; no real Elasticsearch is used. Each action
# is its own queue and worker, so the capture interleaves the three
# actions in no fixed order, but within one action the requests must
# stand in exact injection order.
# The cases are: a harmless dynamic value; dynamic values containing
# '/', '?', '#' and '%' (each must stay inside its URL segment); a
# dynamic index that renders to exactly '..'; a prefixed dynamic
# template whose rendered value contains '../' (the value must remain
# inside the operator's prefix segment); a static pre-encoded search
# index (date-math style) that must reach the server unchanged; and,
# injected after the '..' message, two more harmless messages.
# The '..' value is rejected as a failure of that single message: it
# must be written to the action's error file, it must not send a
# request, and it must not latch the action worker into the data-fail
# state, so the two messages injected after it must still be delivered.
# That delivery-after-rejection is the state-latching oracle: with the
# rejection returned as an action-level error, the later messages never
# reach the capture server. The error record's own content is checked
# as well: valid messages stand before the '..' message in the
# injection order, so at rejection time the worker's last-used URL
# holds the previous message's URL. The rejected message has no URL of
# its own, so its error record must carry an empty url, never the
# inherited one. The local capture server writes its dynamic
# port before rsyslog starts, appends every POST path to a file, and is
# killed by trap. The server is threaded: the three action instances
# hold separate persistent connections, and a single-threaded server
# would starve all but the first connection.
#
# yaml-omelasticsearch-nonbulk-url-encoding.sh runs this file with
# USE_YAML=yes, which loads the module and the actions from YAML.
. ${srcdir:=.}/diag.sh init
require_plugin omelasticsearch

if ! python3 -c 'import sys; sys.exit(sys.version_info < (3, 6))' >/dev/null 2>&1; then
	printf 'SKIP: python3 >= 3.6 is required for local omelasticsearch capture server\n'
	skip_test
fi

cat > "$RSYSLOG_DYNNAME.capture-es.py" <<'PY'
import http.server
import json
import pathlib
import socketserver
import sys

base = pathlib.Path(sys.argv[1])

class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'

    def do_GET(self):
        data = json.dumps({
            'version': {
                'number': '8.0.0',
                'distribution': 'elasticsearch',
                'build_flavor': 'default',
            },
            'tagline': 'You Know, for Search',
        }).encode()
        self.send_response(200)
        self.send_header('Content-Type', 'application/json')
        self.send_header('Content-Length', str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def do_POST(self):
        length = int(self.headers.get('Content-Length', '0'))
        self.rfile.read(length)
        with (base.with_suffix('.paths')).open('a') as f:
            f.write(self.path + '\n')
        data = b'{"errors":false,"items":[{"index":{"status":201}}]}'
        self.send_response(200)
        self.send_header('Content-Type', 'application/json')
        self.send_header('Content-Length', str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def log_message(self, fmt, *args):
        return

class Server(socketserver.ThreadingTCPServer):
    daemon_threads = True
    allow_reuse_address = True

with Server(('127.0.0.1', 0), Handler) as httpd:
    base.with_suffix('.capture.port').write_text(str(httpd.server_address[1]))
    httpd.serve_forever()
PY

python3 "$RSYSLOG_DYNNAME.capture-es.py" "$RSYSLOG_DYNNAME" &
capture_pid=$!
cleanup_capture() {
	kill "$capture_pid" 2>/dev/null || true
	wait "$capture_pid" 2>/dev/null || true
}
trap cleanup_capture EXIT

wait_file_exists "$RSYSLOG_DYNNAME.capture.port" 10
capture_port=$(cat "$RSYSLOG_DYNNAME.capture.port")
ERRFILE="$PWD/$RSYSLOG_DYNNAME.errfile"

generate_conf
add_conf '
template(name="msgTpl" type="string" string="{\"msg\":\"%msg:::json%\"}")
template(name="idxTpl" type="string" string="%hostname%")
template(name="pfxTpl" type="string" string="logs-%hostname%")
'
if [ "${USE_YAML:-no}" = "yes" ]; then
	require_yaml_support
	cat > "$RSYSLOG_DYNNAME.yaml" <<YAMLEOF
modules:
  - load: "../plugins/omelasticsearch/.libs/omelasticsearch"

rulesets:
  - name: esDynIdx
    actions:
      - type: omelasticsearch
        server: "127.0.0.1"
        serverport: "$capture_port"
        bulkmode: "off"
        dynSearchIndex: "on"
        searchIndex: idxTpl
        template: msgTpl
        errorfile: "$ERRFILE"
        esversion.major: "7"
        action.resumeRetryCount: "0"
        action.resumeInterval: "1"
  - name: esDynPfx
    actions:
      - type: omelasticsearch
        server: "127.0.0.1"
        serverport: "$capture_port"
        bulkmode: "off"
        dynSearchIndex: "on"
        searchIndex: pfxTpl
        template: msgTpl
        esversion.major: "7"
        action.resumeRetryCount: "0"
        action.resumeInterval: "1"
  - name: esStatic
    actions:
      - type: omelasticsearch
        server: "127.0.0.1"
        serverport: "$capture_port"
        bulkmode: "off"
        searchIndex: "%3Clogs-static%3E"
        template: msgTpl
        esversion.major: "7"
        action.resumeRetryCount: "0"
        action.resumeInterval: "1"
YAMLEOF
	add_conf '
include(file="'$RSYSLOG_DYNNAME'.yaml")
if $hostname == "web01" or $hostname == "a/b" or $hostname == "a?b" or
   $hostname == "a#b" or $hostname == "a%b" or $hostname == ".." then {
	call esDynIdx
}

if $hostname == "x/../victim-index" then {
	call esDynPfx
}

if $hostname == "statichost" then {
	call esStatic
}
'
else
	add_conf '
module(load="../plugins/omelasticsearch/.libs/omelasticsearch")

if $hostname == "web01" or $hostname == "a/b" or $hostname == "a?b" or
   $hostname == "a#b" or $hostname == "a%b" or $hostname == ".." then {
action(type="omelasticsearch"
       server="127.0.0.1"
       serverport="'$capture_port'"
       bulkmode="off"
       dynSearchIndex="on"
       searchIndex="idxTpl"
       template="msgTpl"
       errorfile="'$ERRFILE'"
       esversion.major="7"
       action.resumeRetryCount="0"
       action.resumeInterval="1")
}

if $hostname == "x/../victim-index" then {
action(type="omelasticsearch"
       server="127.0.0.1"
       serverport="'$capture_port'"
       bulkmode="off"
       dynSearchIndex="on"
       searchIndex="pfxTpl"
       template="msgTpl"
       esversion.major="7"
       action.resumeRetryCount="0"
       action.resumeInterval="1")
}

if $hostname == "statichost" then {
action(type="omelasticsearch"
       server="127.0.0.1"
       serverport="'$capture_port'"
       bulkmode="off"
       searchIndex="%3Clogs-static%3E"
       template="msgTpl"
       esversion.major="7"
       action.resumeRetryCount="0"
       action.resumeInterval="1")
}
'
fi

startup
injectmsg_literal '<167>1 2003-03-01T01:00:00.000Z web01 testprog - - - case-harmless'
injectmsg_literal '<167>1 2003-03-01T01:00:00.000Z a/b testprog - - - case-slash'
injectmsg_literal '<167>1 2003-03-01T01:00:00.000Z a?b testprog - - - case-question'
injectmsg_literal '<167>1 2003-03-01T01:00:00.000Z a#b testprog - - - case-hash'
injectmsg_literal '<167>1 2003-03-01T01:00:00.000Z a%b testprog - - - case-percent'
injectmsg_literal '<167>1 2003-03-01T01:00:00.000Z .. testprog - - - case-dotdot'
injectmsg_literal '<167>1 2003-03-01T01:00:00.000Z x/../victim-index testprog - - - case-prefixed'
injectmsg_literal '<167>1 2003-03-01T01:00:00.000Z statichost testprog - - - case-static'
injectmsg_literal '<167>1 2003-03-01T01:00:00.000Z web01 testprog - - - case-after-dotdot-1'
injectmsg_literal '<167>1 2003-03-01T01:00:00.000Z web01 testprog - - - case-after-dotdot-2'
shutdown_when_empty
wait_shutdown
wait_file_exists "$RSYSLOG_DYNNAME.paths" 10

python3 - "$RSYSLOG_DYNNAME.paths" <<'PY'
import sys
from pathlib import Path

paths = Path(sys.argv[1]).read_text().splitlines()
# The dynamic-index action's requests, in exact injection order. The
# last two entries are the messages injected after the rejected '..'
# message: they stand here only if the rejection did not latch the
# action worker.
dyn_expected = [
    '/web01/_doc',
    '/a%2Fb/_doc',
    '/a%3Fb/_doc',
    '/a%23b/_doc',
    '/a%25b/_doc',
    '/web01/_doc',
    '/web01/_doc',
]
other_expected = [
    '/logs-x%2F..%2Fvictim-index/_doc',
    '/%3Clogs-static%3E/_doc',
]
dyn_seen = [p for p in paths if p in dyn_expected]
if dyn_seen != dyn_expected:
    raise SystemExit('unexpected dynamic-index paths or order: ' + repr(paths))
if sorted(paths) != sorted(dyn_expected + other_expected):
    raise SystemExit('unexpected captured paths: ' + repr(paths))
PY
if [ $? -ne 0 ]; then
	error_exit 1
fi

# The rejected '..' message must stand in the error file as the one and
# only record: counted as failed and written out, per the module's
# data-failure handling, while no other message may appear there. Its
# url must be empty: the record describes the rejected message only,
# not the request of the message delivered before it.
wait_file_exists "$ERRFILE" 10
python3 - "$ERRFILE" <<'PY'
import json
import sys

with open(sys.argv[1]) as f:
    records = [json.loads(line) for line in f if line.strip()]
if len(records) != 1:
    raise SystemExit('expected exactly one error file record, got %d: %r' % (len(records), records))
postdata = records[0]['request']['postdata']
if 'case-dotdot' not in postdata:
    raise SystemExit('error file record does not carry the rejected message: %r' % (records[0],))
if records[0]['request']['url'] != '':
    raise SystemExit('error file record carries an inherited URL: %r' % (records[0],))
PY
if [ $? -ne 0 ]; then
	error_exit 1
fi

exit_test
