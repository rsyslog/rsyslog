#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# smtp.timeout must bound the whole SMTP session, not each read. The helper
# accepts one connection and sends a multi-line greeting continuation line
# ("220-wait") every 0.5 s without ever finishing it, so a per-read socket
# timeout would be reset forever. With smtp.timeout="2" ommail gives up
# after about 2 s, closes the socket and suspends the action.
# Oracle: the helper sees the client close the connection (EOF or a reset
# on send) within its 20 s guard and writes "closed-by-client"; if the
# client is still connected after 20 s it writes "server-timeout".
. ${srcdir:=.}/diag.sh init
PORT_FILE="$RSYSLOG_DYNNAME.smtp.port"
RESULT="$RSYSLOG_DYNNAME.smtp.result"
$PYTHON - "$PORT_FILE" "$RESULT" <<'PY' &
import os
import socket
import sys
import time
with socket.socket() as server:
    server.bind(('127.0.0.1', 0))
    server.listen()
    server.settimeout(30)
    with open(sys.argv[1] + '.tmp', 'w') as f:
        print(server.getsockname()[1], file=f)
    os.rename(sys.argv[1] + '.tmp', sys.argv[1])
    conn, _ = server.accept()
    conn.settimeout(0.5)
    deadline = time.monotonic() + 20
    result = 'server-timeout'
    while time.monotonic() < deadline:
        try:
            conn.sendall(b'220-wait\r\n')
            if conn.recv(4096) == b'':
                result = 'closed-by-client'
                break
        except socket.timeout:
            continue
        except OSError:
            result = 'closed-by-client'
            break
    conn.close()
    with open(sys.argv[2], 'w') as f:
        print(result, file=f)
PY
SMTP_PID=$!
wait_file_exists "$PORT_FILE"
SMTP_PORT=$(cat "$PORT_FILE")
generate_conf
add_conf '
module(load="../plugins/ommail/.libs/ommail")
if $msg contains "msgnum:" then {
    action(type="ommail" mode="smtp" server="127.0.0.1" port="'$SMTP_PORT'"
        smtp.timeout="2" mailfrom="sender@test.invalid" mailto="rcpt@test.invalid"
        subject.text="trickle test" action.resumeRetryCount="0")
}
'
startup
injectmsg 0 1
wait "$SMTP_PID" || error_exit 1
content_check "closed-by-client" "$RESULT"
shutdown_when_empty
wait_shutdown
exit_test
