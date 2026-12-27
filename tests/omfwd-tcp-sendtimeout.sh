#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
## @brief net.sendTimeout closes a plain TCP connection whose receiver stopped reading.
##
## Intent: a receiver that accepts the connection but never reads must not
## block omfwd forever when global(net.sendTimeout) is set.
## Setup: a python receiver with a tiny receive buffer accepts connections,
## never reads, and writes the number of accepted connections to a file.
## Stimulus: enough large messages to fill the socket buffers of both sides.
## Oracle: with net.sendTimeout="2" omfwd gives up the stalled connection and
## reconnects, so the receiver sees a second connection. Without the setting
## the send blocks forever, only one connection is ever made and the wait
## below times out.
## The 60 s wait only bounds the failure case; the pass case needs ~5 s.
## The action has its own queue so that shutdown is not held up by the
## blocked send (the main queue drains, the action queue is discarded).
## OMFWD_SENDTIMEOUT_YAML=1 sets the global parameter through the YAML
## frontend (used by yaml-omfwd-tcp-sendtimeout.sh).
. ${srcdir:=.}/diag.sh init
check_command_available python3

PORT_FILE="$RSYSLOG_DYNNAME.stall_port"
CONN_FILE="$RSYSLOG_DYNNAME.stall_conns"
cat > "$RSYSLOG_DYNNAME.stall.py" <<'EOPY'
import os
import socket
import sys
port_file, conn_file = sys.argv[1], sys.argv[2]
srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
srv.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 4096)
srv.bind(("127.0.0.1", 0))
srv.listen(8)
with open(port_file + ".tmp", "w") as f:
    f.write(str(srv.getsockname()[1]))
os.rename(port_file + ".tmp", port_file)
held = []
while True:
    c, _ = srv.accept()
    held.append(c)  # never read
    with open(conn_file, "w") as f:
        f.write("%d\n" % len(held))
EOPY
python3 "$RSYSLOG_DYNNAME.stall.py" "$PORT_FILE" "$CONN_FILE" &
STALL_PID=$!
trap 'kill $STALL_PID 2>/dev/null' EXIT
wait_file_exists "$PORT_FILE"
STALL_PORT=$(cat "$PORT_FILE")

generate_conf
if [ "${OMFWD_SENDTIMEOUT_YAML:-0}" = "1" ]; then
	cat > "$RSYSLOG_DYNNAME.yaml" <<YAMLEOF
global:
  net.sendTimeout: "2"
YAMLEOF
	add_conf '
include(file="'$RSYSLOG_DYNNAME'.yaml")
'
else
	add_conf '
global(net.sendTimeout="2")
'
fi
add_conf '
template(name="big" type="string" string="%msg% '$(printf 'x%.0s' $(seq 1 2000))'\n")
if $msg contains "msgnum:" then {
	action(type="omfwd" target="127.0.0.1" port="'$STALL_PORT'" protocol="tcp"
	       template="big" action.resumeInterval="1" action.resumeRetryCount="-1"
	       queue.type="LinkedList" queue.size="30000" queue.timeoutShutdown="100"
	       queue.timeoutActionCompletion="100")
}
'
startup
injectmsg 0 20000

conns=0
for _ in $(seq 1 600); do
	conns=$(cat "$CONN_FILE" 2>/dev/null || echo 0)
	[ "${conns:-0}" -ge 2 ] && break
	$TESTTOOL_DIR/msleep 100
done
kill $STALL_PID 2>/dev/null
wait $STALL_PID 2>/dev/null
trap - EXIT
shutdown_immediate
wait_shutdown

if [ "${conns:-0}" -lt 2 ]; then
	echo "FAIL: stalled receiver saw ${conns:-0} connection(s); omfwd never gave up the stalled send"
	error_exit 1
fi
exit_test
