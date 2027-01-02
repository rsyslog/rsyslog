#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
## @brief A TLS beats client that never reads ACKs must not block other sessions.
##
## Intent: when the TLS driver cannot write an ACK (the peer's receive window
## is full), Send() must return to the imbeats event loop instead of retrying
## the write in a busy loop inside the only worker (ANT-2026-BTILC5DE). Both
## the ossl and the gtls driver are checked, each on its own input with
## workerThreads="1".
## Setup/stimulus: client A uses a tiny receive buffer, pipelines one-event
## windows and never reads the ACKs, until its own sends block for 3 s (the
## server has stopped reading it because its ACK write stalls).
## Oracle: client B then sends three windows to the same input, one after the
## other on one connection, and must get each ACK within 10 s. Before the fix
## the single worker spins in Send() for client A and client B never gets an
## ACK. The second and third window check that the driver forgets that it had to
## wait for the data: otherwise it tries to read before it writes the ACK,
## while the client waits for the ACK and sends nothing.
. ${srcdir:=.}/diag.sh init
check_command_available python3

generate_conf
add_conf "
global(
	defaultNetstreamDriverCAFile=\"$srcdir/tls-certs/ca.pem\"
	defaultNetstreamDriverCertFile=\"$srcdir/tls-certs/cert.pem\"
	defaultNetstreamDriverKeyFile=\"$srcdir/tls-certs/key.pem\"
)
"
add_conf '
module(load="../plugins/imbeats/.libs/imbeats")
template(name="outfmt" type="string" string="%msg%\n")
ruleset(name="main") {
  action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
input(type="imbeats" address="127.0.0.1" port="0" workerThreads="1"
      listenPortFileName="'$RSYSLOG_DYNNAME'.ossl.port" ruleset="main"
      streamDriver.name="ossl" streamDriver.mode="1" streamDriver.authMode="anon")
input(type="imbeats" address="127.0.0.1" port="0" workerThreads="1"
      listenPortFileName="'$RSYSLOG_DYNNAME'.gtls.port" ruleset="main"
      streamDriver.name="gtls" streamDriver.mode="1" streamDriver.authMode="anon")
'
startup
wait_file_exists "$RSYSLOG_DYNNAME.ossl.port"
wait_file_exists "$RSYSLOG_DYNNAME.gtls.port"

for drv in ossl gtls; do
	port=$(cat "$RSYSLOG_DYNNAME.$drv.port")
	if ! $PYTHON - "$port" "$drv" <<'PY'
import json, socket, ssl, struct, sys, time

port, drv = int(sys.argv[1]), sys.argv[2]
ctx = ssl._create_unverified_context()
ctx.set_ciphers("ALL:@SECLEVEL=0")

def window(text):
    payload = json.dumps({"message": text}, separators=(",", ":")).encode()
    return (b"2W" + struct.pack(">I", 1) +
            b"2J" + struct.pack(">I", 1) + struct.pack(">I", len(payload)) + payload)

# client A: tiny receive buffer, never reads ACKs
raw_a = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
raw_a.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 2048)
raw_a.settimeout(5)
raw_a.connect(("127.0.0.1", port))
tls_a = ctx.wrap_socket(raw_a, server_hostname="localhost")
tls_a.settimeout(3)
chunk = window("stall-" + drv) * 256
sent = 0
deadline = time.time() + 60
while time.time() < deadline:
    try:
        tls_a.sendall(chunk)
        sent += 1
    except (socket.timeout, TimeoutError):
        break
else:
    raise SystemExit(drv + ": client A never stalled; test setup did not fill the buffers")

# client B: must be served by the same single worker
with socket.create_connection(("127.0.0.1", port), timeout=10) as raw_b:
    raw_b.settimeout(10)
    with ctx.wrap_socket(raw_b, server_hostname="localhost") as tls_b:
        for num in range(1, 4):
            tls_b.sendall(window("second-client-%s-%d" % (drv, num)))
            ack = b""
            try:
                while len(ack) < 6:
                    part = tls_b.recv(6 - len(ack))
                    if not part:
                        raise SystemExit("%s: connection closed before ACK %d" % (drv, num))
                    ack += part
            except (socket.timeout, TimeoutError):
                raise SystemExit("%s: second client got no ACK for window %d within 10 s" % (drv, num))
            if ack != b"2A" + struct.pack(">I", 1):
                raise SystemExit(drv + ": unexpected ACK " + ack.hex())
raw_a.close()
print(drv + ": second client ACKed after %d stalled chunks" % sent)
PY
	then
		error_exit 1
	fi
done

shutdown_when_empty
wait_shutdown
content_check "second-client-ossl-3"
content_check "second-client-gtls-3"
exit_test
