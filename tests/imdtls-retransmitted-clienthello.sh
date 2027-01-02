#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# A retransmitted ClientHello must not stall the DTLS handshake.
# A client retransmits its cookie-bearing ClientHello when the server's
# answer takes longer than the client's retransmission timer, for example on
# a loaded host. The copy reaches the listen socket before the session socket
# is connected. imdtls must not open a second session for the same peer: both
# sessions would share one address pair and neither handshake would finish.
# Setup: a proxy forwards the handshake and sends the second client datagram,
# the ClientHello with cookie, three times in a row.
# Oracle: the proxy log proves that the copies were sent, and the client's
# message is delivered while the session of the first ClientHello still
# exists. A stalled handshake only recovers when that session expires, so
# the delivery deadline must stay clearly below the session lifetime. The
# delivery poll is bounded by TB_TEST_TIMEOUT wall-clock seconds, which
# permits CI scheduling delays, and the imdtls session timeout is set to
# four times that bound, so expiry cannot satisfy the oracle. The deadline
# is measured in elapsed time, not in loop iterations, so that it cannot
# stretch on a slow host. The poll for the proxy port is a setup wait.
. ${srcdir:=.}/diag.sh init
check_command_available python3

export NUMMESSAGES=1
# must stay well above the delivery deadline below, see header
dtls_session_timeout=$(( TB_TEST_TIMEOUT * 4 ))
generate_conf
port_file="$RSYSLOG_DYNNAME.imdtls.port"
add_conf '
global(defaultNetstreamDriverCAFile="'$srcdir'/tls-certs/ca.pem"
       defaultNetstreamDriverCertFile="'$srcdir'/tls-certs/cert.pem"
       defaultNetstreamDriverKeyFile="'$srcdir'/tls-certs/key.pem")
module(load="../plugins/imdtls/.libs/imdtls")
input(type="imdtls" port="0" listenPortFileName="'$port_file'"
      timeout="'$dtls_session_timeout'")
*.* action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
'
startup
port=''
assign_file_content port "$port_file"

client_input="$RSYSLOG_DYNNAME.client.fifo"
client_fd=''
proxy_pid=''
client_pid=''
cleanup_helpers() {
    local pid
    [ -n "$client_fd" ] && exec {client_fd}>&-
    for pid in "$proxy_pid" "$client_pid"; do
        [ -n "$pid" ] && kill "$pid" 2>/dev/null || true
    done
    for pid in "$proxy_pid" "$client_pid"; do
        [ -n "$pid" ] && wait "$pid" 2>/dev/null || true
    done
    proxy_pid='' client_pid='' client_fd=''
    rm -f "$client_input"
}
trap cleanup_helpers EXIT
mkfifo "$client_input"
python3 "$srcdir/imdtls-duplicate-datagram-proxy.py" "$port" 2 3 > "$RSYSLOG_DYNNAME.proxy.log" 2>&1 &
proxy_pid=$!
for ((attempt = 0; attempt < TB_TIMEOUT_STARTSTOP; ++attempt)); do
    grep -q '^PORT ' "$RSYSLOG_DYNNAME.proxy.log" && break
    sleep 0.1
done
proxy_port=$(awk '/^PORT / {print $2; exit}' "$RSYSLOG_DYNNAME.proxy.log")
[ -n "$proxy_port" ] || error_exit 1

openssl s_client -dtls1_2 -connect "127.0.0.1:$proxy_port" -quiet \
    -cert "$srcdir/tls-certs/cert.pem" -key "$srcdir/tls-certs/key.pem" \
    -CAfile "$srcdir/tls-certs/ca.pem" < "$client_input" > "$RSYSLOG_DYNNAME.client.log" 2>&1 &
client_pid=$!
exec {client_fd}> "$client_input"
printf '<13>Nov 13 09:00:00 clienthost retransmit-message\n' >&"$client_fd"

delivered=0
delivery_deadline=$(( SECONDS + TB_TEST_TIMEOUT ))
while (( SECONDS < delivery_deadline )); do
    if grep -q 'retransmit-message' "$RSYSLOG_OUT_LOG" 2>/dev/null; then
        delivered=1
        break
    fi
    sleep 0.1
done
if ! grep -q '^CLIENT 2 sent=3 ' "$RSYSLOG_DYNNAME.proxy.log"; then
    echo "FAIL: the proxy did not send the ClientHello copies"
    cat "$RSYSLOG_DYNNAME.proxy.log"
    error_exit 1
fi
if [ "$delivered" -ne 1 ]; then
    echo "FAIL: handshake stalled after a retransmitted ClientHello; proxy log:"
    cat "$RSYSLOG_DYNNAME.proxy.log"
    error_exit 1
fi
content_check 'retransmit-message'

cleanup_helpers
shutdown_when_empty
wait_shutdown
exit_test
