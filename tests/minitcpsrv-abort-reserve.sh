#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# minitcpsrv -a simulates a dead server by closing its listener and later
# listening again on the same port. While it is offline the
# port must stay reserved: if the kernel or another test could take it, a
# concurrently running test can end up receiving this helper's sender traffic
# (seen as omfwd-lb-1target-retry delivering into omfwd-lb-2target-hash-failover).
# Stimulus: one line makes the helper drop the connection and go offline.
# Oracle, all while offline: a connect is refused and a competing
# SO_REUSEADDR socket cannot bind and listen on the port. Afterwards the
# helper's listen-ready marker reappears, a second line is accepted on the
# same port, and the output file holds exactly both lines.
# Synchronization: the offline phase has no fixed length. The helper stays
# offline (-O) until the probe has made both offline checks and creates the
# release file, so a probe that is scheduled late cannot miss the phase and
# the competing bind cannot race with the helper listening again. The probe
# waits at most TB_TEST_TIMEOUT for the helper to go offline; that and the
# wait for the listen-ready marker are hang protection only.
. ${srcdir:=.}/diag.sh init
skip_platform "SunOS" "minitcpsrv -a port reservation relies on Linux SO_REUSEPORT semantics"
skip_platform "FreeBSD" "minitcpsrv -a port reservation relies on Linux SO_REUSEPORT semantics"
skip_platform "Darwin" "minitcpsrv -a port reservation relies on Linux SO_REUSEPORT semantics"

READY_FILE="$RSYSLOG_DYNNAME.abort-ready"
PORT_FILE="$RSYSLOG_DYNNAME.abort-port"
# -K: keep running while this file exists; otherwise the helper exits as soon
# as its last client is gone, before the second line can arrive.
KEEP_FILE="$RSYSLOG_DYNNAME.abort-keep"
# -O: after the drop, stay offline until this file exists.
RELEASE_FILE="$RSYSLOG_DYNNAME.abort-release"
rm -f "$READY_FILE" "$PORT_FILE" "$RELEASE_FILE"
touch "$KEEP_FILE"
./minitcpsrv -t127.0.0.1 -p 0 -P "$PORT_FILE" -f "$RSYSLOG_OUT_LOG" \
	-L "$READY_FILE" -K "$KEEP_FILE" -O "$RELEASE_FILE" -a -D1 -B1 &
MINITCPSRVR_PIDS="${MINITCPSRVR_PIDS:-} $!"
wait_file_exists "$PORT_FILE"
wait_file_exists "$READY_FILE"
port=$(cat "$PORT_FILE")
rm -f "$READY_FILE"

"$PYTHON" - "$port" "$RELEASE_FILE" "$TB_TEST_TIMEOUT" <<'PY'
from __future__ import print_function
import errno
import socket
import sys
import time

port = int(sys.argv[1])
release_file = sys.argv[2]
client = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
client.connect(('127.0.0.1', port))
client.sendall(b'first\n')
client.close()

# wait until the helper is offline; it then stays offline until the release
# file is created below, however late this probe is scheduled. A probe
# that is still in the listen backlog when the helper shuts the listener down
# is reset instead of refused; that only means "not offline yet", so retry.
deadline = time.time() + int(sys.argv[3])
while True:
    probe = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    try:
        probe.connect(('127.0.0.1', port))
    except socket.error as e:
        probe.close()
        if e.errno == errno.ECONNREFUSED:
            break
        if e.errno != errno.ECONNRESET:
            raise
    else:
        probe.close()
    if time.time() > deadline:
        print('helper never went offline')
        sys.exit(1)
    time.sleep(0.05)

competitor = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
competitor.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
try:
    competitor.bind(('127.0.0.1', port))
    competitor.listen(5)
except socket.error as e:
    if e.errno != errno.EADDRINUSE:
        raise
    print('competitor refused while helper is offline: OK')
else:
    print('competitor could listen on the offline helper port')
    sys.exit(1)
finally:
    competitor.close()

# both offline checks are done: let the helper listen again
with open(release_file, 'w') as f:
    f.write('release\n')
PY
[ "$?" -eq 0 ] || error_exit 1

wait_file_exists "$READY_FILE"
"$PYTHON" - "$port" <<'PY'
import socket
import sys
client = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
client.connect(('127.0.0.1', int(sys.argv[1])))
client.sendall(b'second\n')
client.close()
PY
[ "$?" -eq 0 ] || error_exit 1
wait_file_lines "$RSYSLOG_OUT_LOG" 2
export EXPECTED='first
second'
cmp_exact "$RSYSLOG_OUT_LOG"
rm -f "$KEEP_FILE"
exit_test
