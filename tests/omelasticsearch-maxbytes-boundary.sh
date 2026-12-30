#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
#
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
#
# Regression test for omelasticsearch bulk maxbytes boundaries and request
# duration stats. The local HTTP endpoint records every bulk body. The oracle
# proves that fixed bulk metadata is included in the size estimate: two records
# must be split at the configured boundary. It also proves the impstats request
# count, sum and extrema. Hold the second response longer than an upper
# bound on the first transfer, even when the first request was descheduled.
# Park impstats while both transfers update the resettable counters, then
# require a complete report before shutdown. An oversized first record
# must produce one request, not an empty
# flush followed by that record. The helper writes its port only after bind and
# is terminated during test cleanup.
. ${srcdir:=.}/diag.sh init
require_plugin omelasticsearch
require_plugin impstats
check_command_available python3

PORT_FILE="$RSYSLOG_DYNNAME.esfake.port"
REQUESTS_FILE="$RSYSLOG_DYNNAME.esfake.requests"
STATS_FILE="$RSYSLOG_DYNNAME.esfake.stats"

test_error_exit_handler() {
	if [ -n "${SERVER_PID:-}" ]; then
		kill "$SERVER_PID" 2>/dev/null || true
		wait "$SERVER_PID" 2>/dev/null || true
	fi
}

python3 - "$PORT_FILE" "$REQUESTS_FILE" "$REQUESTS_FILE.start" <<'PY' &
import base64
import os
import json
import sys
import time
from http.server import BaseHTTPRequestHandler, HTTPServer

port_file, requests_file, start_file = sys.argv[1:4]


class Handler(BaseHTTPRequestHandler):
    post_count = 0

    def log_message(self, fmt, *args):
        pass

    def send_json(self, payload):
        data = json.dumps(payload).encode("utf-8")
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        self.send_json({
            "version": {
                "number": "7.17.0",
                "distribution": "elasticsearch",
            }
        })

    def do_POST(self):
        Handler.post_count += 1
        length = int(self.headers.get("Content-Length", "0"))
        body = self.rfile.read(length)
        with open(requests_file, "a", encoding="ascii") as fh:
            fh.write(base64.b64encode(body).decode("ascii") + "\n")
        operations = len(body.splitlines()) // 2
        operation = "index"
        if body:
            operation = next(iter(json.loads(body.splitlines()[0])))
        # Both requests use one synchronous worker. The time from before
        # injection to receipt of request two bounds the full first transfer.
        # Delaying the second by this interval plus 40 ms preserves the
        # 20 ms separation oracle even on heavily scheduled builders.
        if Handler.post_count == 2:
            with open(start_file, encoding="ascii") as fh:
                first_bound = time.monotonic() - float(fh.read())
            time.sleep(first_bound + 0.040)
        else:
            time.sleep(0.005)
        self.send_json({
            "errors": False,
            "items": [{operation: {"status": 201}} for _ in range(operations)],
        })


server = HTTPServer(("127.0.0.1", 0), Handler)
with open(port_file + ".tmp", "w", encoding="ascii") as fh:
    fh.write(f"{server.server_port}\n")
os.replace(port_file + ".tmp", port_file)
server.serve_forever()
PY
SERVER_PID=$!

wait_file_exists_for_process "$PORT_FILE" "$SERVER_PID" "$TB_TIMEOUT_STARTSTOP" "fake Elasticsearch helper" ""
ES_PORT=$(cat "$PORT_FILE")

generate_conf
add_conf '
ruleset(name="stats") {
  action(type="omfile" file="'"$STATS_FILE"'")
}

module(load="../plugins/impstats/.libs/impstats" interval="1" severity="7"
       resetCounters="on" Ruleset="stats" bracketing="on" format="json")
module(load="../plugins/omelasticsearch/.libs/omelasticsearch")
template(name="msgTpl" type="string" string="{\"msg\":\"x\"}")

if $msg contains "msgnum:" then {
action(type="omelasticsearch"
       server="127.0.0.1"
       serverport="'$ES_PORT'"
       bulkmode="on"
       searchIndex="idx"
       searchType="legacy"
       writeoperation="create"
       bulkid="id"
       esversion.major="7"
       maxbytes="109"
       template="msgTpl")
}
'

startup
# BEGIN precedes the counter reads. Wait for the collector itself to park
# so even a scrape already in progress cannot split a duration update.
. "$srcdir/diag.sh" block-stats-flush
echo awaitStatsReportingBlocked | "$TESTTOOL_DIR/diagtalker" -p"$IMDIAG_PORT" |
    grep -q "stats reporting is blocked" || error_exit 1
python3 -c 'import time; print(time.monotonic())' >"$REQUESTS_FILE.start" || error_exit 1
injectmsg 0 2
wait_queueempty
. "$srcdir/diag.sh" allow-single-stats-flush-after-block-and-wait-for-it "$STATS_FILE"
. "$srcdir/diag.sh" await-stats-flush-after-block
shutdown_when_empty
wait_shutdown

python3 - "$REQUESTS_FILE" <<'PY'
import base64
import sys
from pathlib import Path

bodies = [base64.b64decode(line) for line in Path(sys.argv[1]).read_text().splitlines()]
if len(bodies) != 2:
    raise SystemExit(f"expected two boundary-limited bulk requests, got {len(bodies)}")
if any(not body or len(body) > 109 for body in bodies):
    raise SystemExit("boundary-limited bulk request was empty or exceeded 109 bytes")
PY
if [ $? -ne 0 ]; then
	error_exit 1
fi

python3 - "$STATS_FILE" <<'PY'
import json
import sys

stats = []
for line in open(sys.argv[1], encoding="utf-8"):
    json_start = line.find("{")
    if json_start < 0:
        continue
    try:
        record = json.loads(line[json_start:])
    except json.JSONDecodeError:
        continue
    if record.get("origin") == "omelasticsearch" and record.get("requests.count"):
        stats.append(record)

if not stats:
    raise SystemExit("missing omelasticsearch request-duration impstats record")

count = sum(record["requests.count"] for record in stats)
total = sum(record["requests.time_ms"] for record in stats)
minimum = min(record["requests.time_ms.min"] for record in stats)
maximum = max(record["requests.time_ms.max"] for record in stats)
if count != 2 or total < count or not 1 <= minimum < maximum <= total or maximum - minimum < 20 or total != minimum + maximum:
    raise SystemExit(f"invalid request-duration stats: {stats}")
PY
if [ $? -ne 0 ]; then
	error_exit 1
fi

: > "$REQUESTS_FILE"
generate_conf
add_conf '
module(load="../plugins/omelasticsearch/.libs/omelasticsearch")
template(name="msgTpl" type="string" string="{\"msg\":\"x\"}")

if $msg contains "msgnum:" then {
action(type="omelasticsearch"
       server="127.0.0.1"
       serverport="'$ES_PORT'"
       bulkmode="on"
       searchIndex="idx"
       searchType="legacy"
       writeoperation="create"
       bulkid="id"
       esversion.major="7"
       maxbytes="48"
       template="msgTpl")
}
'

startup
injectmsg 0 1
shutdown_when_empty
wait_shutdown

python3 - "$REQUESTS_FILE" <<'PY'
import base64
import sys
from pathlib import Path

bodies = [base64.b64decode(line) for line in Path(sys.argv[1]).read_text().splitlines()]
if len(bodies) != 1 or not bodies[0]:
    raise SystemExit("oversized first record caused an empty bulk request")
PY
if [ $? -ne 0 ]; then
	error_exit 1
fi

kill "$SERVER_PID" 2>/dev/null || true
wait "$SERVER_PID" 2>/dev/null || true
exit_test
