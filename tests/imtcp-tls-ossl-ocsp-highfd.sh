#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Intent: the OpenSSL driver's OCSP lookup must not crash rsyslogd when the
# socket it opens for the responder is numbered FD_SETSIZE (1024) or higher.
# ocsp_connect() used select()/FD_SET, which writes outside the fd_set for
# such descriptors (ASan: stack-buffer-overflow; fortified builds abort).
#
# Setup: imtcp with the ossl driver and TlsRevocationCheck="on", plus an
# imptcp listener. The test raises the descriptor limit, opens 1100 idle
# plain TCP connections to imptcp so rsyslogd holds more than 1024
# descriptors, then connects once with a CA-signed client certificate whose
# AIA names an OCSP responder on a closed local port.
# Oracle: rsyslogd logs that it could not connect to the responder, which
# proves that the OCSP lookup ran to its end with a high descriptor, and then
# shuts down cleanly (the testbench fails on any sanitizer report). Before the
# lookup the test checks that more than 1024 descriptors are open. The
# handshake itself is expected to fail (no responder answers, OCSP
# hard-fails), so tcpflood runs with --check-only and its result is ignored.
# added 2026-12-13 by rgerhards
. ${srcdir:=.}/diag.sh init
skip_TSAN "getaddrinfo_a(), whose internal glibc thread TSan does not support"
command -v openssl >/dev/null || skip_test "openssl CLI missing"
command -v python3 >/dev/null || skip_test "python3 missing"
[ -f ../plugins/imptcp/.libs/imptcp.so ] || skip_test "imptcp not built"
ulimit -n 4096 2>/dev/null || skip_test "cannot raise descriptor limit to 4096"

# client certificate with an OCSP URL, signed by the testbench CA
CERTDIR="$RSYSLOG_DYNNAME.certs"
mkdir -p "$CERTDIR"
OCSP_PORT=$(get_free_port)
cat > "$CERTDIR/ext.cnf" <<EOC
authorityInfoAccess=OCSP;URI:http://127.0.0.1:$OCSP_PORT/
extendedKeyUsage=clientAuth,serverAuth
EOC
openssl req -new -newkey rsa:2048 -nodes -subj "/CN=ocsp-client.example.net" \
	-keyout "$CERTDIR/key.pem" -out "$CERTDIR/req.pem" 2>/dev/null || error_exit 1
openssl x509 -req -in "$CERTDIR/req.pem" -CA "$srcdir/tls-certs/ca.pem" \
	-CAkey "$srcdir/tls-certs/ca-key.pem" -CAserial "$CERTDIR/ca.srl" -CAcreateserial -days 2 \
	-extfile "$CERTDIR/ext.cnf" -out "$CERTDIR/cert.pem" 2>/dev/null || error_exit 1

generate_conf
add_conf '
global(	processInternalMessages="on"
	defaultNetstreamDriverCAFile="'$srcdir/tls-certs/ca.pem'"
	defaultNetstreamDriverCertFile="'$srcdir/tls-certs/cert.pem'"
	defaultNetstreamDriverKeyFile="'$srcdir/tls-certs/key.pem'"
)
module(	load="../plugins/imtcp/.libs/imtcp"
	StreamDriver.Name="ossl"
	StreamDriver.Mode="1"
	StreamDriver.AuthMode="x509/certvalid"
	StreamDriver.TlsRevocationCheck="on" )
input(type="imtcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port")
module(load="../plugins/imptcp/.libs/imptcp")
input(type="imptcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.imptcp_port")

if $syslogtag contains "rsyslogd" and $msg contains "OCSP" then
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
'
startup
assign_file_content IMPTCP_PORT "$RSYSLOG_DYNNAME.imptcp_port"

# hold 1100 idle connections until the stop file appears
python3 - "$IMPTCP_PORT" "$RSYSLOG_DYNNAME.idle_ready" "$RSYSLOG_DYNNAME.idle_stop" <<'EOP' &
import os, resource, socket, sys, time
resource.setrlimit(resource.RLIMIT_NOFILE, (4096, 4096))
port, ready, stop = int(sys.argv[1]), sys.argv[2], sys.argv[3]
socks = []
for _ in range(1100):
    s = socket.create_connection(("127.0.0.1", port))
    socks.append(s)
open(ready, "w").close()
deadline = time.time() + 120
while not os.path.exists(stop) and time.time() < deadline:
    time.sleep(0.2)
EOP
IDLE_PID=$!
for _ in $(seq 1 300); do
	[ -f "$RSYSLOG_DYNNAME.idle_ready" ] && break
	$TESTTOOL_DIR/msleep 100
done
[ -f "$RSYSLOG_DYNNAME.idle_ready" ] || { touch "$RSYSLOG_DYNNAME.idle_stop"; error_exit 1; }
$TESTTOOL_DIR/msleep 1000	# let imptcp accept the backlog
if [ -d "/proc/$(getpid)/fd" ]; then
	nfd=$(find "/proc/$(getpid)/fd" -mindepth 1 2>/dev/null | wc -l)
	echo "rsyslogd descriptors before handshake: $nfd"
	if [ "$nfd" -le 1024 ]; then
		touch "$RSYSLOG_DYNNAME.idle_stop"
		echo "FAIL: rsyslogd does not hold more than 1024 descriptors"
		error_exit 1
	fi
fi

tcpflood --check-only -p$TCPFLOOD_PORT -m1 -Ttls -x$srcdir/tls-certs/ca.pem -Z"$CERTDIR/cert.pem" \
	-z"$CERTDIR/key.pem" >/dev/null 2>&1
for _ in $(seq 1 300); do
	grep -q "OCSP: Failed to connect" "$RSYSLOG_OUT_LOG" 2>/dev/null && break
	kill -0 "$(getpid)" 2>/dev/null || break
	$TESTTOOL_DIR/msleep 100
done

if ! kill -0 "$(getpid)" 2>/dev/null; then
	touch "$RSYSLOG_DYNNAME.idle_stop"
	wait $IDLE_PID
	echo "FAIL: rsyslogd died during the OCSP lookup with more than 1024 descriptors open"
	error_exit 1
fi
touch "$RSYSLOG_DYNNAME.idle_stop"
wait $IDLE_PID
shutdown_when_empty
wait_shutdown
content_check "OCSP: Failed to connect to 127.0.0.1:$OCSP_PORT"
rm -rf "$CERTDIR"
exit_test
