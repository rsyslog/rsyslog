#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Regression test: imbeats deadlines must not count the time a session waits
# in the work queue for a free worker after the peer has already sent data.
#
# Setup: one worker thread, idleTimeout=2s, and a Direct ruleset that writes
# each event and then passes it to an omprog action with confirmMessages="on".
# The omprog program is a gate script: it confirms a message only once a
# release file exists. As the ruleset is Direct, the single imbeats worker is
# blocked inside the submission of an event for as long as the gate is shut.
# Stimulus: connection A sends a 4-event window. The gate creates a "held"
# file when it holds A's first event, so the worker is then known to be
# blocked. Connection B then connects and sends a complete 1-event window; it
# waits in the work queue. The client keeps the gate shut until idleTimeout
# plus 2s have passed on the monotonic clock since B's window was sent. Just
# before it opens the gate it checks that the output file still holds only
# A's first event and that B's socket has nothing to read, i.e. the worker was
# held by A for all that time and B was neither served nor closed. That fixed
# wait is the point of the test, not a synchronization aid: B must be older
# than idleTimeout when the worker picks it up. The 2s on top give the
# listener time to accept and queue B; the client cannot observe that step.
# Oracle: A is ACKed with 4 and B is ACKed with 1, and all five events are
# written in that order. Before the fix the worker evaluated B's idle
# deadline from the accept time when it finally picked B up, closed B as idle
# and never ACKed it (the client sees EOF or reset).
# All other waits (for the held file, for the ACKs, and the gate's own wait
# for the release file) are bounded by the testbench timeout.
#
# The forgiveness only exists on the epoll dispatcher: the portable poll
# fallback queues sessions without readiness information and charges the wait
# by design, so B would legitimately be closed as idle there. The test is
# therefore skipped (77) on builds without epoll, probed the same way imbeats
# itself decides (HAVE_SYS_EPOLL_H plus HAVE_EPOLL_CREATE).
. ${srcdir:=.}/diag.sh init

if ! grep -q '^#define HAVE_SYS_EPOLL_H 1' ../config.h ||
	! grep -q '^#define HAVE_EPOLL_CREATE 1' ../config.h; then
	echo "imbeats charges the work-queue wait without the epoll dispatcher"
	exit 77
fi
require_plugin omprog

IDLE_TIMEOUT=2
GATE="./$RSYSLOG_DYNNAME.gate.sh"
GATE_RELEASE="$RSYSLOG_DYNNAME.gate.release"
GATE_HELD="$RSYSLOG_DYNNAME.gate.held"

# The gate confirms every message it reads, but not before the release file
# exists. It gives up after the testbench timeout so that it cannot outlive a
# failed test.
cat > "$GATE" <<'GATE_SCRIPT'
#!/bin/bash
release=$1
held=$2
limit=$3
msleep=$4
echo OK
while read -r _; do
	if [ ! -e "$release" ]; then
		: > "$held"
		end=$(( $(date +%s) + limit ))
		while [ ! -e "$release" ]; do
			if [ "$(date +%s)" -ge "$end" ]; then
				exit 1
			fi
			"$msleep" 50
		done
	fi
	echo OK
done
GATE_SCRIPT
chmod +x "$GATE"

generate_conf
add_conf '
module(load="../plugins/imbeats/.libs/imbeats")
module(load="../plugins/omprog/.libs/omprog")

template(name="outfmt" type="string" string="%msg%\n")

ruleset(name="main" queue.type="Direct") {
  action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
  action(type="omprog" template="outfmt"
         binary="'$GATE' '$GATE_RELEASE' '$GATE_HELD' '$TB_TEST_TIMEOUT' '$TESTTOOL_DIR'/msleep"
         confirmMessages="on"
         confirmTimeout="'$(( (TB_TEST_TIMEOUT + 60) * 1000 ))'")
}

input(type="imbeats"
      port="0"
      listenPortFileName="'$RSYSLOG_DYNNAME'.imbeats.port"
      ruleset="main"
      idleTimeout="'$IDLE_TIMEOUT'"
      workerThreads="1")
'

startup
assign_rs_port "$RSYSLOG_DYNNAME.imbeats.port"

if ! $PYTHON - "$RS_PORT" "$RSYSLOG_OUT_LOG" "$GATE_RELEASE" "$GATE_HELD" \
	"$IDLE_TIMEOUT" "$TB_TEST_TIMEOUT" > "$RSYSLOG_DYNNAME.imbeats.ack" <<'PY'
import json
import os
import select
import socket
import struct
import sys
import time

port = int(sys.argv[1])
out_log = sys.argv[2]
gate_release = sys.argv[3]
gate_held = sys.argv[4]
idle_timeout = int(sys.argv[5])
wait_limit = int(sys.argv[6])


def window(prefix, count):
    frames = []
    for seq in range(1, count + 1):
        payload = json.dumps({"message": "%s-%d" % (prefix, seq)}, separators=(",", ":")).encode()
        frames.append(b"2J" + struct.pack(">I", seq) + struct.pack(">I", len(payload)) + payload)
    return b"2W" + struct.pack(">I", count) + b"".join(frames)


def recv_ack(sock, name):
    data = b""
    try:
        while len(data) < 6:
            chunk = sock.recv(6 - len(data))
            if not chunk:
                break
            data += chunk
    except (ConnectionResetError, TimeoutError, socket.timeout) as exc:
        print("%s error %s" % (name, type(exc).__name__))
        return
    print("%s %s" % (name, data.hex() if data else "eof"))


sock_a = socket.create_connection(("127.0.0.1", port), timeout=wait_limit)
sock_a.settimeout(wait_limit)
sock_a.sendall(window("busy", 4))

# Wait until the gate holds A's first event: the worker is now blocked.
deadline = time.monotonic() + wait_limit
while time.monotonic() < deadline:
    if os.path.exists(gate_held):
        break
    time.sleep(0.05)
else:
    sys.exit("worker never started submitting connection A")

sock_b = socket.create_connection(("127.0.0.1", port), timeout=wait_limit)
sock_b.settimeout(wait_limit)
sock_b.sendall(window("queued", 1))
b_sent = time.monotonic()

# Barrier: keep the worker blocked in A until B has waited longer than
# idleTimeout. This wait is what the test is about; see the header.
hold = idle_timeout + 2
while time.monotonic() - b_sent < hold:
    time.sleep(0.05)

# Still inside the hold: the worker must not have got past A's first event,
# and B must have been neither answered nor closed.
with open(out_log, encoding="utf-8", errors="replace") as f:
    written = f.read().splitlines()
if written != ['{"message":"busy-1"}']:
    sys.exit("gate did not hold the worker in connection A: %r" % (written,))
readable, _, _ = select.select([sock_b], [], [], 0)
if readable:
    sys.exit("connection B was answered or closed while A held the worker")
sys.stderr.write(
    "B waited %.1fs behind A, idleTimeout is %ds\n" % (time.monotonic() - b_sent, idle_timeout)
)

with open(gate_release, "w"):
    pass

recv_ack(sock_a, "A")
recv_ack(sock_b, "B")
sock_a.close()
sock_b.close()
PY
then
	: > "$GATE_RELEASE" # do not leave the worker blocked during cleanup
	error_exit 1
fi

shutdown_when_empty
wait_shutdown

# diag.sh's cmp_exact consumes this conventionally named variable.
# shellcheck disable=SC2034
EXPECTED='{"message":"busy-1"}
{"message":"busy-2"}
{"message":"busy-3"}
{"message":"busy-4"}
{"message":"queued-1"}'
cmp_exact

# shellcheck disable=SC2034
EXPECTED='A 324100000004
B 324100000001'
cmp_exact "$RSYSLOG_DYNNAME.imbeats.ack"

exit_test
