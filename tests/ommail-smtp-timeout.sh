#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# ommail in SMTP mode must not block forever on a server that accepts the
# connection but never sends its greeting. The helper below accepts one
# connection, stays silent and records whether the client closes it.
# With smtp.timeout="2" ommail gives up after about 2 s, closes the socket
# and suspends the action. Oracle: the helper sees EOF within its 20 s guard
# (it writes "closed-by-client"); without the timeout the client never
# closes and the helper writes "server-timeout" instead.
# OMMAIL_SMTP_TIMEOUT_YAML=1 configures the action through the YAML frontend
# (used by yaml-ommail-smtp-timeout.sh).
. ${srcdir:=.}/diag.sh init
PORT_FILE="$RSYSLOG_DYNNAME.smtp.port"
RESULT="$RSYSLOG_DYNNAME.smtp.result"
$PYTHON - "$PORT_FILE" "$RESULT" <<'PY' &
import os
import socket
import sys
with socket.socket() as server:
    server.bind(('127.0.0.1', 0))
    server.listen()
    server.settimeout(30)
    with open(sys.argv[1] + '.tmp', 'w') as f:
        print(server.getsockname()[1], file=f)
    os.rename(sys.argv[1] + '.tmp', sys.argv[1])
    conn, _ = server.accept()
    conn.settimeout(20)
    try:
        result = 'closed-by-client' if conn.recv(4096) == b'' else 'unexpected-data'
    except socket.timeout:
        result = 'server-timeout'
    conn.close()
    with open(sys.argv[2], 'w') as f:
        print(result, file=f)
PY
SMTP_PID=$!
wait_file_exists "$PORT_FILE"
SMTP_PORT=$(cat "$PORT_FILE")
generate_conf
if [ "${OMMAIL_SMTP_TIMEOUT_YAML:-0}" = "1" ]; then
	cat > "$RSYSLOG_DYNNAME.yaml" <<YAMLEOF
modules:
  - load: "../plugins/ommail/.libs/ommail"
rulesets:
  - name: mail
    actions:
      - type: ommail
        mode: smtp
        server: "127.0.0.1"
        port: "$SMTP_PORT"
        smtp.timeout: 2
        mailfrom: "sender@test.invalid"
        mailto: "rcpt@test.invalid"
        subject.text: "timeout test"
        action.resumeRetryCount: 0
YAMLEOF
	add_conf '
include(file="'$RSYSLOG_DYNNAME'.yaml")
if $msg contains "msgnum:" then call mail
'
else
	add_conf '
module(load="../plugins/ommail/.libs/ommail")
if $msg contains "msgnum:" then {
    action(type="ommail" mode="smtp" server="127.0.0.1" port="'$SMTP_PORT'"
        smtp.timeout="2" mailfrom="sender@test.invalid" mailto="rcpt@test.invalid"
        subject.text="timeout test" action.resumeRetryCount="0")
}
'
fi
startup
injectmsg 0 1
wait "$SMTP_PID" || error_exit 1
content_check "closed-by-client" "$RESULT"
shutdown_when_empty
wait_shutdown
exit_test
