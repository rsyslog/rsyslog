#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Verify that imuxsock closes every descriptor delivered through SCM_RIGHTS,
# including descriptors attached to zero-length datagrams and the visible
# portion of an ancillary record truncated by the fixed receive buffer. The oracle compares /proc fd counts after a warm-up message;
# at most two transient descriptors are tolerated, while the vulnerable path
# retains dozens. Delivered message count is the processing-completion oracle.
. ${srcdir:=.}/diag.sh init

if [ "$(uname -s)" != "Linux" ] || [ ! -d /proc/self/fd ]; then
    echo "This test requires Linux SCM_RIGHTS and /proc fd accounting."
    exit 77
fi
if ! $PYTHON -c 'import array, socket; assert hasattr(socket, "SCM_RIGHTS")' >/dev/null 2>&1; then
    echo "This test requires Python SCM_RIGHTS support."
    exit 77
fi

export NUMMESSAGES=6
socket_path="$RSYSLOG_DYNNAME-testbench_socket"

generate_conf
add_conf '
module(load="../plugins/imuxsock/.libs/imuxsock" sysSock.use="off")
input(type="imuxsock" Socket="'$socket_path'")

template(name="outfmt" type="string" string="%rawmsg%\n")
*.notice action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
'
startup

# Warm up lazy output and worker descriptors before taking the baseline.
$PYTHON - "$socket_path" <<'PY'
import socket
import sys

sock = socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM)
sock.connect(sys.argv[1])
sock.send(b"<13>imuxsock-fd-warmup")
PY
wait_file_lines "$RSYSLOG_OUT_LOG" 1
wait_queueempty
baseline_lines=$(wc -l <"$RSYSLOG_OUT_LOG")

rsyslog_pid=$(cat "$RSYSLOG_PIDBASE.pid")
baseline_fds=$(find "/proc/$rsyslog_pid/fd" -mindepth 1 -maxdepth 1 | wc -l)

send_rights() {
    $PYTHON - "$socket_path" "$1" "$2" <<'PY'
import array
import os
import socket
import sys

sock = socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM)
sock.connect(sys.argv[1])
count, label = int(sys.argv[2]), sys.argv[3]
fds = [os.open("/dev/null", os.O_RDONLY) for _ in range(count)]
try:
    rights = array.array("i", fds)
    # An empty label sends a zero-length datagram that carries only rights.
    message = "<13>imuxsock-fd-{}".format(label).encode("ascii") if label else b""
    sock.sendmsg([message], [(socket.SOL_SOCKET, socket.SCM_RIGHTS, rights)])
finally:
    for fd in fds:
        os.close(fd)
PY
}

# Synchronizing each send with delivery avoids depending on AF_UNIX datagram
# wakeup behavior while still accumulating enough leaked fds to fail unfixed.
for index in 0 1 2 3; do
    send_rights 8 "$index"
    wait_file_lines "$RSYSLOG_OUT_LOG" $((baseline_lines + index + 1))
done

# Zero-length datagrams produce no output line but still install descriptors.
# They are not synchronized individually; the next non-empty datagram on the
# same socket is received after them and serves as the completion point.
for index in 0 1 2 3; do
    send_rights 8 ""
done

# This record exceeds imuxsock's ancillary buffer and exercises MSG_CTRUNC.
send_rights 64 truncated

wait_file_lines "$RSYSLOG_OUT_LOG" $((baseline_lines + 5))
wait_queueempty
after_fds=$(find "/proc/$rsyslog_pid/fd" -mindepth 1 -maxdepth 1 | wc -l)
if [ "$after_fds" -gt $((baseline_fds + 2)) ]; then
    echo "FAIL: imuxsock retained SCM_RIGHTS descriptors (baseline=$baseline_fds after=$after_fds)"
    ls -l "/proc/$rsyslog_pid/fd"
    error_exit 1
fi

shutdown_when_empty
wait_shutdown
content_count_check "imuxsock-fd-" 6 "$RSYSLOG_OUT_LOG"
exit_test
