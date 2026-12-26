#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
#
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
#
# Functional test for omelasticsearch dynErrorFile. A local HTTP endpoint
# accepts every bulk request but reports every item as failed, so each request
# produces one record in the error file. The error file name is rendered from
# $!fn (the message text, or a fixed string for one message) through a
# template with secpath-replace, which dynErrorFile requires.
#
# The oracle checks that:
# - one error file per distinct rendered name exists in a "sub" directory
#   that does not exist yet (parent directories are created);
# - every record in a file only contains documents whose message selected that
#   file, which proves that bulk batches are split when the name changes;
# - message text with "/" and ".." (an attempt to leave the directory) is
#   sanitized by secpath-replace, so no file is created outside of it;
# - a second action with maxbytes="1" splits the batch on every message; the
#   split must keep the error file name of the new batch (regression check
#   for a NULL name after a maxbytes reset), so the same files and document
#   counts must appear in its own directory;
# - control characters in a rendered name are escaped (#ooo) when the name
#   is shown in a diagnostic: a third action writes below a regular file, so
#   every open fails, and the diagnostic for a name with an embedded newline
#   must show "#012" instead of starting a new line. The newline comes from
#   a RainerScript string, because message text has its control characters
#   escaped on receive already.
# The endpoint writes its dynamic port before rsyslog starts and is killed by
# trap. The shutdown waits until the queue is empty, so all records exist
# before the oracle runs.
. ${srcdir:=.}/diag.sh init
require_plugin omelasticsearch
check_command_available python3

ERRDIR="$(pwd)/${RSYSLOG_DYNNAME}.errdir"
ERRDIR2="$(pwd)/${RSYSLOG_DYNNAME}.errdir2"
# a regular file used as directory: every open below it fails with ENOTDIR
BLOCKED="$(pwd)/${RSYSLOG_DYNNAME}.blocked"
: > "$BLOCKED"
ESCAPED="$(pwd)/${RSYSLOG_DYNNAME}.escaped.err"

cat > "$RSYSLOG_DYNNAME.fail-es.py" <<'PY'
import http.server
import json
import pathlib
import socketserver
import sys

base = pathlib.Path(sys.argv[1])


class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'

    def reply(self, data):
        data = json.dumps(data).encode()
        self.send_response(200)
        self.send_header('Content-Type', 'application/json')
        self.send_header('Content-Length', str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        self.reply({'version': {'number': '8.0.0', 'distribution': 'elasticsearch',
                                'build_flavor': 'default'},
                    'tagline': 'You Know, for Search'})

    def do_POST(self):
        length = int(self.headers.get('Content-Length', '0'))
        body = self.rfile.read(length).decode()
        nitems = len([line for line in body.splitlines() if line]) // 2
        item = {'index': {'status': 400, 'error': {'type': 'mapper_parsing_exception',
                                                   'reason': 'test rejection'}}}
        self.reply({'errors': True, 'items': [item] * nitems})

    def log_message(self, fmt, *args):
        return


socketserver.ThreadingTCPServer.daemon_threads = True
with socketserver.ThreadingTCPServer(("127.0.0.1", 0), Handler) as httpd:
    base.with_suffix('.fail-es.port').write_text(str(httpd.server_address[1]))
    httpd.serve_forever()
PY

python3 "$RSYSLOG_DYNNAME.fail-es.py" "$RSYSLOG_DYNNAME" &
es_pid=$!
cleanup_es() {
	kill "$es_pid" 2>/dev/null || true
	wait "$es_pid" 2>/dev/null || true
}
trap cleanup_es EXIT

wait_file_exists "$RSYSLOG_DYNNAME.fail-es.port" 10
es_port=$(cat "$RSYSLOG_DYNNAME.fail-es.port")

generate_conf
add_conf '
module(load="../plugins/omelasticsearch/.libs/omelasticsearch")
template(name="docTpl" type="string" string="{\"msg\":\"%msg:::json%\"}")
template(name="errFileTpl" type="string" string="'$ERRDIR'/sub/%$!fn:::secpath-replace%.err")
template(name="errFileTpl2" type="string" string="'$ERRDIR2'/sub/%$!fn:::secpath-replace%.err")
template(name="errFileTpl3" type="string" string="'$BLOCKED'/%$!fn:::secpath-replace%.err")

if $programname == "testprog" then {
	if $msg == "ctrlname" then {
		set $!fn = "ctl\nFORGEDLINE";
	} else {
		set $!fn = $msg;
	}
	action(type="omelasticsearch"
	       server="127.0.0.1"
	       serverport="'$es_port'"
	       searchIndex="rsyslog_testbench"
	       template="docTpl"
	       bulkmode="on"
	       errorFile="errFileTpl"
	       dynErrorFile="on"
	       dynErrorFileCacheSize="2"
	       action.resumeRetryCount="0"
	       action.resumeInterval="1")
	action(type="omelasticsearch"
	       server="127.0.0.1"
	       serverport="'$es_port'"
	       searchIndex="rsyslog_testbench"
	       template="docTpl"
	       bulkmode="on"
	       maxbytes="1"
	       errorFile="errFileTpl2"
	       dynErrorFile="on"
	       action.resumeRetryCount="0"
	       action.resumeInterval="1")
	action(type="omelasticsearch"
	       server="127.0.0.1"
	       serverport="'$es_port'"
	       searchIndex="rsyslog_testbench"
	       template="docTpl"
	       bulkmode="on"
	       errorFile="errFileTpl3"
	       dynErrorFile="on"
	       action.resumeRetryCount="0"
	       action.resumeInterval="1")
}
action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
'

startup
injectmsg_literal '<167>1 2003-03-01T01:00:00.000Z host testprog - - - docA'
injectmsg_literal '<167>1 2003-03-01T01:00:00.000Z host testprog - - - docB'
injectmsg_literal '<167>1 2003-03-01T01:00:00.000Z host testprog - - - docA'
injectmsg_literal '<167>1 2003-03-01T01:00:00.000Z host testprog - - - docA'
injectmsg_literal '<167>1 2003-03-01T01:00:00.000Z host testprog - - - sub/docC'
injectmsg_literal '<167>1 2003-03-01T01:00:00.000Z host testprog - - - ../'${RSYSLOG_DYNNAME}'.escaped'
injectmsg_literal '<167>1 2003-03-01T01:00:00.000Z host testprog - - - ctrlname'
injectmsg_literal '<167>1 2003-03-01T01:00:00.000Z host testprog - - - docB'
shutdown_when_empty
wait_shutdown

if [ -e "$ESCAPED" ]; then
	echo "FAIL: error file was created outside of the dynErrorFile base directory"
	error_exit 1
fi
content_check "error opening error file $BLOCKED/ctl#012FORGEDLINE.err"
check_not_present "^FORGEDLINE"

python3 - "$RSYSLOG_DYNNAME" "$ERRDIR" "$ERRDIR2" <<'PY'
import json
import sys
from pathlib import Path


def check(errdir):
    errdir = Path(errdir)
    dyn = sys.argv[1]
    # secpath-replace turns "/" into "_" and neutralizes the leading ".."
    expected = {'sub/docA.err': ('docA', 3), 'sub/docB.err': ('docB', 2),
                'sub/sub_docC.err': ('sub/docC', 1),
                'sub/.._%s.escaped.err' % dyn: ('../%s.escaped' % dyn, 1),
                'sub/ctl\nFORGEDLINE.err': ('ctrlname', 1)}
    found = sorted(str(p.relative_to(errdir)) for p in errdir.rglob('*') if p.is_file())
    if found != sorted(expected):
        raise SystemExit('unexpected error files: ' + repr(found))
    for name, (msg, ndocs) in expected.items():
        docs = 0
        for line in (errdir / name).read_text().splitlines():
            record = json.loads(line)
            postdata = record['request']['postdata']
            for doc in postdata.splitlines()[1::2]:
                if json.loads(doc) != {'msg': msg}:
                    raise SystemExit('%s holds a document of another file: %s' % (name, doc))
                docs += 1
        if docs != ndocs:
            raise SystemExit('%s: expected %d documents, found %d' % (name, ndocs, docs))


for d in sys.argv[2:]:
    check(d)
PY
if [ $? -ne 0 ]; then
	error_exit 1
fi

exit_test
