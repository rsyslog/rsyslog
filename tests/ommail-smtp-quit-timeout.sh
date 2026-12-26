#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# A mail that the server has accepted must not be sent again when the session
# then hits smtp.timeout. The helper completes the SMTP dialog up to the 250
# reply for the mail data, but never answers QUIT and keeps the connection
# open. With smtp.timeout="2" ommail closes it after about 2 s.
# Two messages are injected: the helper serves two connections and records the
# "msgnum" of each mail. Oracle: the two connections carry messages 0 and 1.
# If the first mail counted as failed, the action would be suspended and the
# second connection would be the resume check, which carries no mail, followed
# by message 0 again.
. ${srcdir:=.}/diag.sh init
PORT_FILE="$RSYSLOG_DYNNAME.smtp.port"
RESULT="$RSYSLOG_DYNNAME.smtp.result"
$PYTHON - "$PORT_FILE" "$RESULT" <<'PY' &
import os
import re
import socket
import sys
seen = []
with socket.socket() as server:
    server.bind(('127.0.0.1', 0))
    server.listen(5)
    server.settimeout(30)
    with open(sys.argv[1] + '.tmp', 'w') as f:
        print(server.getsockname()[1], file=f)
    os.rename(sys.argv[1] + '.tmp', sys.argv[1])
    for _ in range(2):
        conn, _ = server.accept()
        with conn, conn.makefile('rb') as rd:
            conn.settimeout(20)
            conn.sendall(b'220 test\r\n')
            in_data = False
            for line in rd:
                if in_data:
                    found = re.search(rb'msgnum:(\d+)', line)
                    if found:
                        seen.append(str(int(found.group(1))))
                    if line == b'.\r\n':
                        in_data = False
                        conn.sendall(b'250 accepted\r\n')
                elif line.upper().startswith(b'DATA'):
                    in_data = True
                    conn.sendall(b'354 go\r\n')
                elif line.upper().startswith(b'QUIT'):
                    pass  # stay silent; the loop ends when the client closes
                else:
                    conn.sendall(b'250 ok\r\n')
with open(sys.argv[2], 'w') as f:
    print('delivered: ' + ' '.join(seen), file=f)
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
        subject.text="quit test" action.resumeRetryCount="-1" action.resumeInterval="1")
}
'
startup
injectmsg 0 2
wait "$SMTP_PID" || error_exit 1
content_check "delivered: 0 1" "$RESULT"
shutdown_when_empty
wait_shutdown
exit_test
