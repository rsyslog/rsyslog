#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
## @brief imdtls listeners must not let SO_REUSEADDR sockets share their port.
##
## Intent: imdtls set SO_REUSEADDR and SO_REUSEPORT on its UDP listener. For
## UDP, SO_REUSEADDR lets a socket of ANY local user bind the same address and
## receive DTLS traffic meant for rsyslog (ANT-2026-VRPA5XWN, imdtls variant).
## imdtls now uses only SO_REUSEPORT, which Linux restricts to sockets of the
## same user. The listener is opened before rsyslogd drops its privileges, the
## per-client sockets afterwards, so the listener must belong to the later user.
## Oracle: a helper socket that sets only SO_REUSEADDR (what another user can
## do) tries to bind the imdtls port. It must fail with EADDRINUSE. Before the
## fix the bind succeeded. A DTLS delivery afterwards proves the per-client
## sockets still bind with SO_REUSEPORT only. Run as root, rsyslogd also drops
## its privileges here; without the change of the owner nothing is delivered.
. ${srcdir:=.}/diag.sh init
check_command_available python3
. $srcdir/privdrop_common.sh
PRIVDROP=
if [ "$EUID" -eq 0 ]; then
	rsyslog_testbench_setup_testuser
	PRIVDROP='$PrivDropToUser '${TESTBENCH_TESTUSER[username]}
fi
export NUMMESSAGES=10
PORT_RCVR_FILE="$RSYSLOG_DYNNAME.imdtls.port"
generate_conf
add_conf '
'"$PRIVDROP"'
global(	defaultNetstreamDriverCAFile="'$srcdir/tls-certs/ca.pem'"
	defaultNetstreamDriverCertFile="'$srcdir/tls-certs/cert.pem'"
	defaultNetstreamDriverKeyFile="'$srcdir/tls-certs/key.pem'")
module(load="../plugins/imdtls/.libs/imdtls")
input(type="imdtls" port="0" listenPortFileName="'$PORT_RCVR_FILE'")
template(name="outfmt" type="string" string="%msg:F,58:2%\n")
:msg, contains, "msgnum:" action(type="omfile" template="outfmt" file="'$RSYSLOG_OUT_LOG'")
'
startup
assign_file_content PORT_RCVR "$PORT_RCVR_FILE"

if ! python3 - "$PORT_RCVR" <<'PY'
import errno, socket, sys
port = int(sys.argv[1])
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
try:
    s.bind(("0.0.0.0", port))
except OSError as e:
    if e.errno == errno.EADDRINUSE:
        sys.exit(0)
    raise
print("FAIL: a SO_REUSEADDR socket could bind the imdtls port %d" % port)
sys.exit(1)
PY
then
	error_exit 1
fi

tcpflood -b1 -W1000 -p"$PORT_RCVR" -m"$NUMMESSAGES" -Tdtls -x"$srcdir/tls-certs/ca.pem" -Z"$srcdir/tls-certs/cert.pem" -z"$srcdir/tls-certs/key.pem" -L0
wait_file_lines
shutdown_when_empty
wait_shutdown
seq_check
exit_test
