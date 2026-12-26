#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# ommail must close its SMTP connection when the server rejects a delivery,
# not only after a successful QUIT. The helper speaks just enough SMTP to
# answer RCPT with 550 and then waits up to 5 s for the client to close the
# connection. It serves three connections: three ommail actions each try
# to deliver the same single message once (resumeRetryCount 0). Oracle: the
# helper reports "closed" for all three; a leaked socket shows "open".
. ${srcdir:=.}/diag.sh init
PORT_FILE="$RSYSLOG_DYNNAME.smtp.port"
RESULT="$RSYSLOG_DYNNAME.smtp.result"
$PYTHON - "$PORT_FILE" "$RESULT" <<'PY' &
import os
import socket
import sys
results = []
with socket.socket() as server:
    server.bind(('127.0.0.1', 0))
    server.listen(5)
    server.settimeout(30)
    with open(sys.argv[1] + '.tmp', 'w') as f:
        print(server.getsockname()[1], file=f)
    os.rename(sys.argv[1] + '.tmp', sys.argv[1])
    for _ in range(3):
        conn, _ = server.accept()
        with conn:
            conn.settimeout(10)
            conn.sendall(b'220 test\r\n')
            buf = b''
            state = 'open'
            try:
                while True:
                    data = conn.recv(4096)
                    if not data:
                        state = 'closed-early'
                        break
                    buf += data
                    while b'\r\n' in buf:
                        line, buf = buf.split(b'\r\n', 1)
                        cmd = line[:4].upper()
                        if cmd == b'RCPT':
                            conn.sendall(b'550 rejected\r\n')
                            conn.settimeout(5)
                            try:
                                while conn.recv(4096):
                                    pass
                                state = 'closed'
                            except socket.timeout:
                                state = 'open'
                            raise StopIteration
                        conn.sendall(b'250 ok\r\n')
            except StopIteration:
                pass
            except socket.timeout:
                state = 'no-rcpt'
            results.append(state)
with open(sys.argv[2], 'w') as f:
    print(' '.join(results), file=f)
PY
SMTP_PID=$!
wait_file_exists "$PORT_FILE"
SMTP_PORT=$(cat "$PORT_FILE")
generate_conf
add_conf '
module(load="../plugins/ommail/.libs/ommail")
if $msg contains "msgnum:" then {
    action(type="ommail" mode="smtp" server="127.0.0.1" port="'$SMTP_PORT'"
        mailfrom="sender@test.invalid" mailto="rcpt@test.invalid"
        subject.text="reject test 1" action.resumeRetryCount="0")
    action(type="ommail" mode="smtp" server="127.0.0.1" port="'$SMTP_PORT'"
        mailfrom="sender@test.invalid" mailto="rcpt@test.invalid"
        subject.text="reject test 2" action.resumeRetryCount="0")
    action(type="ommail" mode="smtp" server="127.0.0.1" port="'$SMTP_PORT'"
        mailfrom="sender@test.invalid" mailto="rcpt@test.invalid"
        subject.text="reject test 3" action.resumeRetryCount="0")
}
'
startup
injectmsg 0 1
wait "$SMTP_PID" || error_exit 1
content_check "closed closed closed" "$RESULT"
shutdown_when_empty
wait_shutdown
exit_test
