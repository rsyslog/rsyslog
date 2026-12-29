#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Intent: all CivetWeb worker threads of an imhttp input share one rate
# limiter, so it must run in its locked mode. Without the lock, two workers
# that reduce repeated messages can release the same stored message twice,
# which aborts rsyslogd.
#
# Setup: imhttp with $RepeatedMsgReduction on. Stimulus: 16 parallel
# keep-alive clients post batches of lines with a global sequence number. No
# two lines are equal, so nothing may be reduced, but every line replaces the
# stored previous message in the shared limiter.
# Oracle: every request is answered with 200, every number is stored exactly
# once and rsyslogd shuts down cleanly. A race is not certain in a single
# request; the load is large enough that repeated runs of the unfixed code
# all failed. With the lock the result does not depend on timing.
# The yaml- companion sets USE_YAML=yes to load module and input from YAML.
. ${srcdir:=.}/diag.sh init
check_command_available python3
export NUM_CLIENTS=${NUM_CLIENTS:-16}
export NUM_REQUESTS=${NUM_REQUESTS:-25}
export NUM_LINES=100
export NUMMESSAGES=$((NUM_CLIENTS * NUM_REQUESTS * NUM_LINES))
export QUEUE_EMPTY_CHECK_FUNC=wait_file_lines
generate_conf
add_conf '
$RepeatedMsgReduction on
'
if [ "${USE_YAML:-no}" = "yes" ]; then
	cat > "$RSYSLOG_DYNNAME.yaml" <<YAMLEOF
modules:
  - load: "../contrib/imhttp/.libs/imhttp"
    ports: "127.0.0.1:0"
    listenportfilename: "$RSYSLOG_DYNNAME.imhttp.port"

inputs:
  - type: imhttp
    endpoint: "/post"
    ruleset: rs
YAMLEOF
	add_conf '
include(file="'$RSYSLOG_DYNNAME'.yaml")
'
else
	add_conf '
module(load="../contrib/imhttp/.libs/imhttp" ports="127.0.0.1:0"
       listenportfilename="'$RSYSLOG_DYNNAME'.imhttp.port")
input(type="imhttp" endpoint="/post" ruleset="rs")
'
fi
add_conf '
template(name="outfmt" type="string" string="%msg:F,58:2%\n")
ruleset(name="rs") {
	if $msg contains "msgnum:" then
		action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'
startup
assign_file_content IMHTTP_PORT "$RSYSLOG_DYNNAME.imhttp.port"
$PYTHON - "$IMHTTP_PORT" "$NUM_CLIENTS" "$NUM_REQUESTS" "$NUM_LINES" <<'PYEOF'
import http.client
import sys
import threading

port, clients, requests, lines = map(int, sys.argv[1:])
errors = []


def client(num):
    try:
        conn = http.client.HTTPConnection("127.0.0.1", port, timeout=60)
        for r in range(requests):
            first = (num * requests + r) * lines
            body = "".join("<13>Dec 26 10:00:00 host tag: msgnum:%8.8d:\n" % n for n in range(first, first + lines))
            conn.request("POST", "/post", body)
            resp = conn.getresponse()
            resp.read()
            if resp.status != 200:
                raise RuntimeError("HTTP status %d" % resp.status)
        conn.close()
    except Exception as e:
        errors.append(repr(e))


threads = [threading.Thread(target=client, args=(i,)) for i in range(clients)]
for t in threads:
    t.start()
for t in threads:
    t.join()
if errors:
    sys.exit("FAIL: %d clients failed, first: %s" % (len(errors), errors[0]))
PYEOF
[ $? -eq 0 ] || error_exit 1
shutdown_when_empty
wait_shutdown
seq_check
exit_test
