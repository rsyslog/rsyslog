#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# Two mixed-mode listeners use opposite TCP/GSS source ACLs. A plaintext
# loopback message must be delivered only where the TCP ACL permits it.
# Wait for peer close/reset before draining both queues so a late delivery
# on the rejecting listener cannot make a false pass.
. "${srcdir:=.}/diag.sh" init
require_plugin imgssapi

setup_listener() {
    local instance=$1 tcp_acl=$2 gss_acl=$3 result=$4
    generate_conf "$instance"
    add_conf "
module(load=\"../plugins/imgssapi/.libs/imgssapi\")
\$AllowedSender TCP,$tcp_acl
\$AllowedSender GSS,$gss_acl
\$InputGSSServerPermitPlainTCP on
\$InputGSSListenPortFileName $RSYSLOG_DYNNAME.$result.port
\$InputGSSServerRun 0
if \$msg contains 'gss-plain-acl-probe' then action(type=\"omfile\" file=\"$RSYSLOG_DYNNAME.$result.log\")
" "$instance"
    startup "$instance"
}

setup_listener "" 127.0.0.1 192.0.2.1 allowed
setup_listener 2 192.0.2.1 127.0.0.1 denied
assign_file_content ALLOW_PORT "$RSYSLOG_DYNNAME.allowed.port"
assign_file_content DENY_PORT "$RSYSLOG_DYNNAME.denied.port"

if ! "$PYTHON" - "$ALLOW_PORT" "$DENY_PORT" <<'PY'
import errno
import socket
import sys

for index, port in enumerate(sys.argv[1:]):
    peer = socket.create_connection(("127.0.0.1", int(port)), timeout=20)
    try:
        peer.sendall(b"<13>Dec  2 12:00:00 host probe: gss-plain-acl-probe\n")
        try:
            peer.shutdown(socket.SHUT_WR)
        except socket.error as exc:
            # A rejected connection can already be closed at shutdown.
            if index == 0 or exc.errno not in (errno.ENOTCONN, errno.ECONNRESET):
                raise
        while peer.recv(1024):
            pass
    except socket.error as exc:
        if index == 0 or exc.errno not in (errno.EPIPE, errno.ECONNRESET):
            raise
    finally:
        peer.close()
PY
then
    error_exit 1
fi

wait_file_lines "$RSYSLOG_DYNNAME.allowed.log" 1
shutdown_when_empty
wait_shutdown
shutdown_when_empty 2
wait_shutdown 2
content_count_check "gss-plain-acl-probe" 1 "$RSYSLOG_DYNNAME.allowed.log"
check_file_not_exists "$RSYSLOG_DYNNAME.denied.log"
exit_test
