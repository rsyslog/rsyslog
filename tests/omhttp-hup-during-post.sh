#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# With reloadonhup="on", a HUP must not free the curl handles while a worker
# is posting with them. The stub writes a marker file when the first POST has
# arrived and then holds that request until the test writes a release file
# after issue_HUP returned (bounded at 60 s), so the HUP always lands while
# the request is in progress. Then a second message is sent, which must use
# the reloaded handles.
# Oracle: the request in progress does not fail (the old code freed the
# handles from the HUP thread during the request; curl then failed it with
# error 43 and the action was suspended), the stub received both messages,
# rsyslog logged that it reloaded the handles, and the run is free of
# sanitizer errors.
# With OMHTTP_HUP_YAML=1 (yaml-omhttp-hup-during-post.sh) the omhttp action,
# including reloadonhup, is configured through the YAML frontend instead.
. ${srcdir:=.}/diag.sh init
port_file="$RSYSLOG_DYNNAME.http.port"
record="$RSYSLOG_DYNNAME.http.requests"
started="$RSYSLOG_DYNNAME.http.started"
release="$RSYSLOG_DYNNAME.http.release"
$PYTHON - "$port_file" "$record" "$started" "$release" <<'PY' &
import http.server
import os
import socketserver
import sys
import time

port_file, record, started, release = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4]
first = [True]


class H(http.server.BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_POST(self):
        body = self.rfile.read(int(self.headers.get("Content-Length", 0) or 0))
        if first[0]:
            first[0] = False
            with open(started, "w") as f:
                f.write("started\n")
            deadline = time.time() + 60
            while not os.path.exists(release) and time.time() < deadline:
                time.sleep(0.05)
        with open(record, "a") as f:
            f.write(body.decode(errors="replace") + "\n")
        self.send_response(200)
        self.send_header("Content-Length", "2")
        self.end_headers()
        self.wfile.write(b"OK")

    def do_GET(self):
        self.send_response(200)
        self.send_header("Content-Length", "2")
        self.end_headers()
        self.wfile.write(b"OK")


# http.server.ThreadingHTTPServer needs Python 3.7; CentOS 8 has 3.6
class ThreadingServer(socketserver.ThreadingMixIn, http.server.HTTPServer):
    daemon_threads = True


srv = ThreadingServer(("127.0.0.1", 0), H)
with open(port_file + ".tmp", "w") as f:
    f.write(str(srv.server_address[1]))
os.rename(port_file + ".tmp", port_file)
srv.serve_forever()
PY
stub_pid=$!
trap 'kill $stub_pid 2>/dev/null' EXIT
wait_file_exists "$port_file"
generate_conf
if [ "${OMHTTP_HUP_YAML:-0}" = "1" ]; then
	cat > "${RSYSLOG_DYNNAME}.yaml" <<YAMLEOF
modules:
  - load: "../contrib/omhttp/.libs/omhttp"

templates:
  - name: tpl
    type: string
    string: "%msg:F,58:2%"

rulesets:
  - name: http
    actions:
      - type: omhttp
        server: "127.0.0.1"
        serverport: "$(cat "$port_file")"
        usehttps: "off"
        template: tpl
        batch: "off"
        reloadonhup: "on"
YAMLEOF
	add_conf '
include(file="'${RSYSLOG_DYNNAME}'.yaml")
if $msg contains "msgnum:" then call http
syslog.* action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
'
else
	add_conf '
module(load="../contrib/omhttp/.libs/omhttp")
template(name="tpl" type="string" string="%msg:F,58:2%")
if $msg contains "msgnum:" then
	action(type="omhttp" server="127.0.0.1" serverport="'$(cat "$port_file")'"
	       usehttps="off" template="tpl" batch="off" reloadonhup="on")
syslog.* action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
'
fi
startup
injectmsg 0 1
wait_file_exists "$started"
issue_HUP
touch "$release"
injectmsg 1 1
shutdown_when_empty
wait_shutdown
cat "$record"
if grep -q "server failure" "$RSYSLOG_OUT_LOG"; then
    error_exit 1 "the HUP broke the request in progress"
fi
grep -q '^00000000$' "$record" || error_exit 1 "first message not received"
grep -q '^00000001$' "$record" || error_exit 1 "second message not received"
content_check "reloading curl handles after HUP"
exit_test
