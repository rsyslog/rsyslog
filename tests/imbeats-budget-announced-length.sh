#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# imbeats must charge a frame payload to maxInFlightBytes as the bytes arrive,
# not the full announced length up front. Before the fix a peer could send a
# window header and a JSON frame length (10 bytes in total, no payload) and
# reserve the whole input budget until frameTimeout, so every other sender's
# window was closed without ACK.
#
# Setup: maxInFlightBytes=1048576, default maxFrameSize (10 MiB).
# Stimulus: a holder connection announces a JSON frame of 1048575 bytes (the
# whole budget) and sends no payload. Once impstats (every second) shows a
# nonzero resource_bytes, the holder's frame has its buffer, with and without
# the fix. Only then a legitimate sender sends a one-event window, retried for
# up to 5 s. Afterwards a 200000-byte event is sent, which needs the payload
# buffer to grow several times.
# Oracle: the legitimate window and the large event are ACKed and both events
# reach the output while the holder is still connected; impstats shows the
# budget back at 0 within 30 s after all connections closed. Without the fix the
# holder's reservation makes every legitimate window fail for the full 5 s retry
# window (frameTimeout is 30 s), so the ACK never arrives.
. ${srcdir:=.}/diag.sh init

generate_conf
add_conf '
module(load="../plugins/impstats/.libs/impstats" interval="1"
       log.file="'$RSYSLOG_DYNNAME'.spool/imbeats-stats.log"
       log.syslog="off" format="cee")
module(load="../plugins/imbeats/.libs/imbeats")

template(name="outfmt" type="string" string="%msg:1:40%\n")

ruleset(name="main") {
  action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}

input(type="imbeats"
      port="0"
      listenPortFileName="'$RSYSLOG_DYNNAME'.imbeats.port"
      ruleset="main"
      workerThreads="2"
      maxInFlightBytes="1048576")
'

startup
assign_rs_port "$RSYSLOG_DYNNAME.imbeats.port"

if ! $PYTHON - "$RS_PORT" "$RSYSLOG_DYNNAME.spool/imbeats-stats.log" <<'PY'
import json
import select
import socket
import struct
import sys
import time

port = int(sys.argv[1])
stats_file = sys.argv[2]
ack1 = b"2A" + struct.pack(">I", 1)


def window(frame):
    return b"2W" + struct.pack(">I", 1) + frame


def json_frame(payload, seq=1):
    return b"2J" + struct.pack(">I", seq) + struct.pack(">I", len(payload)) + payload


def retry_until_ack(frame, deadline, what):
    last = b""
    while time.monotonic() < deadline:
        with socket.create_connection(("127.0.0.1", port), timeout=2) as sock:
            sock.settimeout(2)
            sock.sendall(window(frame))
            try:
                last = sock.recv(6)
            except (ConnectionResetError, BrokenPipeError, socket.timeout):
                last = b""
            if last == ack1:
                return
        select.select([], [], [], 0.05)
    raise SystemExit(f"{what} was not ACKed while the holder announced a large frame; last={last.hex()}")


def holder_charged():
    try:
        with open(stats_file, encoding="utf-8") as fh:
            for line in fh:
                if "@cee: " in line and line.endswith("\n"):
                    data = json.loads(line.split("@cee: ", 1)[1])
                    if data.get("name") == "imbeats" and data.get("resource_bytes", 0) > 0:
                        return True
    except FileNotFoundError:
        pass
    return False


def wait_holder_charged(deadline):
    while time.monotonic() < deadline:
        if holder_charged():
            return
        select.select([], [], [], 0.1)
    raise SystemExit("impstats never showed the buffer of the holder's frame")


holder = socket.create_connection(("127.0.0.1", port), timeout=5)
try:
    # announce the whole budget, send no payload
    holder.sendall(b"2W" + struct.pack(">I", 1) + b"2J" + struct.pack(">I", 1) + struct.pack(">I", 1048575))
    wait_holder_charged(time.monotonic() + 20)
    small = json.dumps({"message": "legit-small"}, separators=(",", ":")).encode()
    retry_until_ack(json_frame(small), time.monotonic() + 5, "small window")
    big = json.dumps({"message": "legit-big-" + "x" * 200000}, separators=(",", ":")).encode()
    retry_until_ack(json_frame(big), time.monotonic() + 5, "large window")
finally:
    holder.close()
PY
then
	error_exit 1
fi

# The holder kept the value above 0 until it disconnected, so a newest record
# with 0 after a nonzero one proves that its buffer was released.
if ! $PYTHON - "$RSYSLOG_DYNNAME.spool/imbeats-stats.log" <<'PY'
import json
import sys
import time

deadline = time.monotonic() + 30
while True:
    values = []
    with open(sys.argv[1], encoding="utf-8") as fh:
        for line in fh:
            if "@cee: " in line and line.endswith("\n"):
                data = json.loads(line.split("@cee: ", 1)[1])
                if data.get("name") == "imbeats":
                    values.append(data.get("resource_bytes"))
    if any(values) and values[-1] == 0:
        break
    if time.monotonic() > deadline:
        raise SystemExit(f"resource accounting did not return to zero: {values}")
    time.sleep(0.1)
PY
then
	error_exit 1
fi

shutdown_when_empty
wait_shutdown

EXPECTED='{"message":"legit-small"}
{"message":"legit-big-xxxxxxxxxxxxxxxxxx'
cmp_exact

exit_test
