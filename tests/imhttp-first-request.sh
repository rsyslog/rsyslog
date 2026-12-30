#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# A client reading the published port can reach CivetWeb while ruleset
# queues are still starting. Start the client first and issue exactly one
# POST. Both the HTTP response and the single delivered payload must match.
. "${srcdir:=.}/diag.sh" init
check_command_available python3
generate_conf
port_file="$RSYSLOG_DYNNAME.http-port"
add_conf '
module(load="../contrib/imhttp/.libs/imhttp"
       ports="127.0.0.1:0" listenPortFileName="'"$port_file"'")
input(type="imhttp" endpoint="/first" ruleset="deliver")
template(name="outfmt" type="string" string="%rawmsg%\n")
ruleset(name="deliver") {
    action(type="omfile" file="'"$RSYSLOG_OUT_LOG"'" template="outfmt")
}
'
# These independent queues widen the real activation window without
# delaying the input thread or changing the server's request handling.
for ((i = 0; i < 75; ++i)); do
	add_conf 'ruleset(name="other'"$i"'" queue.type="FixedArray" queue.size="1000") {
    stop
}'
done

stop_client() {
	if [ -n "${client:-}" ]; then
		kill "$client" 2>/dev/null || :
		wait "$client" 2>/dev/null || :
		client=
	fi
}
trap stop_client EXIT
python3 - "$port_file" "$TB_TEST_TIMEOUT" <<'PY' &
import http.client
from pathlib import Path
import sys
import time

path = Path(sys.argv[1])
Path(str(path) + ".watching").write_text("ready")
deadline = time.monotonic() + int(sys.argv[2])
while time.monotonic() < deadline:
    if path.exists():
        port = path.read_text().strip()
        if port:
            break
    time.sleep(0.001)
else:
    raise SystemExit("imhttp did not publish a port")
client = http.client.HTTPConnection("127.0.0.1", int(port), timeout=int(sys.argv[2]))
try:
    client.request("POST", "/first", "first-record", {"Content-Type": "text/plain"})
    response = client.getresponse()
    response.read()
    if response.status != 200:
        raise SystemExit("first POST returned HTTP %d" % response.status)
finally:
    client.close()
PY
client=$!
wait_file_exists_for_process "$port_file.watching" "$client" "$TB_TIMEOUT_STARTSTOP" "HTTP client"
startup
client_status=0
wait "$client" || client_status=$?
client=
if [ "$client_status" -ne 0 ]; then
	error_exit 1
fi
wait_file_lines --abort-on-oversize "$RSYSLOG_OUT_LOG" 1
shutdown_when_empty
wait_shutdown
export EXPECTED=first-record
cmp_exact
exit_test
