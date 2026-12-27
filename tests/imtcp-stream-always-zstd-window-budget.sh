#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# added 2026-07-13 by Codex, released under ASL 2.0
# Exercises the listener-wide zstd decoder-window budget with deliberately held
# frames. Diagnostics prove exact aggregate rejection and oversized-window
# rejection; delivered messages prove reservations are released after close,
# completion, and decode failure. A complete 64 MiB-advertised frame proves the
# default accepts its exact boundary before a held first window rejects a
# concurrent second window. An explicit-zero listener holds three simultaneous
# windows and later completes them. Non-final blocks confirm each reservation
# before the next phase. Match rejections by peer port and require all seven
# deliveries, including a replacement on a still-open connection.
. ${srcdir:=.}/diag.sh init
require_plugin imtcp
require_plugin lmzstdw ../runtime
check_command_available python3
export NUMMESSAGES=7
export QUEUE_EMPTY_CHECK_FUNC=wait_file_lines

generate_conf
add_conf '
global(processInternalMessages="on")

module(load="../plugins/imtcp/.libs/imtcp")
input(type="imtcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.limited_port"
	compression.mode="stream:always"
	compression.driver="zstd"
	compression.maxTotalZstdWindowBytes="2097152")
input(type="imtcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.default_port"
	compression.mode="stream:always"
	compression.driver="zstd")
input(type="imtcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.unlimited_port"
	compression.mode="stream:always"
	compression.driver="zstd"
	compression.maxTotalZstdWindowBytes="0")

if $syslogtag contains "rsyslogd" then {
	action(type="omfile" file="'$RSYSLOG2_OUT_LOG'")
	stop
}
template(name="outfmt" type="string" string="%msg%\n")
if $msg contains "window-budget-ready" then
	action(type="omfile" file="'$RSYSLOG_DYNNAME'.ready" template="outfmt")
if $msg contains "window-budget-control" then
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
'
startup

printf '<129>Mar 10 01:00:00 127.0.0.1 tag: window-budget-control\n' > "$RSYSLOG_DYNNAME.rawmsg"

python3 - "$RSYSLOG_DYNNAME.limited_port" "$RSYSLOG_DYNNAME.default_port" "$RSYSLOG_DYNNAME.unlimited_port" "$RSYSLOG2_OUT_LOG" \
    "$RSYSLOG_OUT_LOG" "$RSYSLOG_DYNNAME.rawmsg" "$RSYSLOG_DYNNAME.ready" "$TB_TEST_TIMEOUT" <<'PY' || error_exit 1
import os
import socket
import sys
import time


timeout = int(sys.argv[8])
ready_path = sys.argv[7]


def read_port(path):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        try:
            with open(path, "r", encoding="ascii") as stream:
                return int(stream.read().strip())
        except (FileNotFoundError, ValueError):
            time.sleep(0.05)
    raise SystemExit(f"listener port was not published: {path}")


limited_port = read_port(sys.argv[1])
default_port = read_port(sys.argv[2])
unlimited_port = read_port(sys.argv[3])
diagnostic_path = sys.argv[4]
output_path = sys.argv[5]
payload_path = sys.argv[6]


def wait_for(path, needle, deadline):
    while time.monotonic() < deadline:
        try:
            with open(path, "rb") as stream:
                if needle in stream.read():
                    return True
        except FileNotFoundError:
            pass
        time.sleep(0.05)
    return False


def check_rejection(sock, data, *parts):
    # Source ports may recur on a different listener. Only consider
    # diagnostics emitted since this request, and wait for server close.
    try:
        offset = os.path.getsize(diagnostic_path)
    except FileNotFoundError:
        offset = 0
    if data is None:
        sock.shutdown(socket.SHUT_WR)
    else:
        sock.sendall(data)
    try:
        if sock.recv(1):
            raise SystemExit("unexpected server data while waiting for close")
    except ConnectionResetError:
        pass
    peer = b"(127.0.0.1:%d), driver=zstd" % sock.getsockname()[1]
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        try:
            with open(diagnostic_path, "rb") as stream:
                stream.seek(offset)
                for line in stream:
                    if peer in line and all(part in line for part in parts):
                        return
        except FileNotFoundError:
            pass
        time.sleep(0.05)
    raise SystemExit(f"missing diagnostic for {peer}: {parts}")


def connect(port):
    return socket.create_connection(("127.0.0.1", port), timeout=timeout)


# Standard zstd magic, a frame descriptor without a content size, and window
# descriptors for 1 MiB, 4 MiB, and 64 MiB.
header_1m = bytes.fromhex("28b52ffd0050")
header_4m = bytes.fromhex("28b52ffd0060")
header_64m = bytes.fromhex("28b52ffd0080")

with open(payload_path, "rb") as stream:
    control = stream.read().rstrip(b"\n")


def raw_tail(payload, final=True):
    # The low bit marks the last block of a frame.
    body = payload + b"\n"
    return (int(final) | (len(body) << 3)).to_bytes(3, "little") + body


def complete_frame(payload, header=header_1m):
    return header + raw_tail(payload)


def hold(sock, header, label):
    marker = b"window-budget-ready-" + label
    message = control.replace(b"window-budget-control", marker)
    sock.sendall(header + raw_tail(message, final=False))
    if not wait_for(ready_path, marker, time.monotonic() + timeout):
        raise SystemExit(f"missing reservation marker: {marker}")


held_one = connect(limited_port)
hold(held_one, header_1m, b"one")
held_two = connect(limited_port)
hold(held_two, header_1m, b"two")

with connect(limited_port) as denied:
    check_rejection(denied, header_1m, b"zstd decoder window budget exhausted")

with connect(limited_port) as oversized:
    check_rejection(oversized, header_4m, b"zstd decoder window budget exhausted")

# The omitted setting uses the finite 64 MiB default. First complete an exactly
# 64 MiB-advertised frame: its delivered message proves the boundary is
# admitted, rather than merely proving a later rejection occurred. Then hold a
# 64 MiB window and verify that a concurrent second one is rejected.
with connect(default_port) as default_boundary:
    default_boundary.sendall(complete_frame(control + b"-default-boundary", header_64m))
if not wait_for(output_path, b"window-budget-control-default-boundary", time.monotonic() + timeout):
    raise SystemExit("default budget rejected a 64 MiB advertised window")

default_held = connect(default_port)
hold(default_held, header_64m, b"default")
with connect(default_port) as default_denied:
    check_rejection(default_denied, header_64m, b"zstd decoder window budget exhausted")
default_held.close()

# Closing one held session must make exactly one 1 MiB slot reusable. Split the
# replacement header across writes to exercise fragmented-header retention.
# Observe EOF processing before opening one replacement. Never replay a
# probe because a previously accepted message can be delayed in the queue.
check_rejection(held_one, None, b"zstd stream ended before trailer")
held_one.close()
first_completed = connect(limited_port)
first_completed.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
frame = complete_frame(control + b"-close-release")
first_completed.sendall(frame[:2])
time.sleep(0.05)
first_completed.sendall(frame[2:])
if not wait_for(output_path, b"window-budget-control-close-release", time.monotonic() + timeout):
    raise SystemExit("closing an incomplete frame did not release its reservation")

# Keep the completed TCP connection open. A new frame filling the remaining slot succeeds only
# if frame completion released the decoder context and reservation.
with connect(limited_port) as completed_again:
    completed_again.sendall(complete_frame(control + b"-completion-release"))
if not wait_for(output_path, b"window-budget-control-completion-release", time.monotonic() + timeout):
    raise SystemExit("completed frame retained its decoder-window reservation")
first_completed.close()

# Keep one slot occupied so a leaked reservation blocks the next frame.
with connect(limited_port) as corrupt:
    hold(corrupt, header_1m, b"corrupt")
    check_rejection(corrupt, bytes.fromhex("060000"), b"received invalid compressed stream")
with connect(limited_port) as error_release:
    error_release.sendall(complete_frame(control + b"-error-release"))
if not wait_for(output_path, b"window-budget-control-error-release", time.monotonic() + timeout):
    raise SystemExit("decode failure did not release its decoder-window reservation")
held_two.close()

# Explicit zero must leave aggregate accounting disabled. Hold three 1 MiB
# headers simultaneously, then complete all three and require all messages.
unlimited = [connect(unlimited_port) for _ in range(3)]
for index, connection in enumerate(unlimited, start=1):
    hold(connection, header_1m, f"unlimited-{index}".encode("ascii"))
for index, connection in enumerate(unlimited, start=1):
    connection.sendall(raw_tail(control + f"-unlimited-{index}".encode("ascii")))
for connection in unlimited:
    connection.close()
for index in range(1, 4):
    needle = f"window-budget-control-unlimited-{index}".encode("ascii")
    if not wait_for(output_path, needle, time.monotonic() + timeout):
        raise SystemExit("explicit zero imposed an aggregate decoder-window cap")
PY

wait_file_lines "$RSYSLOG_OUT_LOG" 7
shutdown_when_empty
wait_shutdown

[ "$(wc -l < "$RSYSLOG_OUT_LOG")" -eq 7 ] || error_exit 1
content_check "zstd decoder window budget exhausted" "$RSYSLOG2_OUT_LOG"
content_check "window-budget-control-default-boundary" "$RSYSLOG_OUT_LOG"
content_check "window-budget-control-close-release" "$RSYSLOG_OUT_LOG"
content_check "window-budget-control-completion-release" "$RSYSLOG_OUT_LOG"
content_check "window-budget-control-error-release" "$RSYSLOG_OUT_LOG"
content_check "window-budget-control-unlimited-1" "$RSYSLOG_OUT_LOG"
content_check "window-budget-control-unlimited-2" "$RSYSLOG_OUT_LOG"
content_check "window-budget-control-unlimited-3" "$RSYSLOG_OUT_LOG"

exit_test
