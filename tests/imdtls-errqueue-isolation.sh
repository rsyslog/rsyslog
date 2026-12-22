#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Check that a DTLS client whose session ends with a fatal alert cannot make
# imdtls close the session of another client. One thread serves all sessions of
# an input, and the alert leaves an error in the OpenSSL error queue of that
# thread. SSL_get_error() must not take it for the result of the next read on
# another session.
#
# Setup: one client keeps its session open and logs over it. In between a second
# client asks for a renegotiation, which OpenSSL servers decline by default; the
# client library answers that with a fatal alert, and the client ends.
# Each message is awaited in the output file before the next step. Only the end
# of the second session is not visible from outside, so the test gives imdtls
# 500 ms to read the alert. If that were too short, the test could miss the
# defect, but it could not fail without one.
#
# Pass: all messages arrive in sequence. Fail: imdtls closes the open session,
# the messages after that are lost and the wait for them times out.
# Skip: the openssl tool did not end the second session as described.
# yaml-imdtls-errqueue-isolation.sh runs the same with the YAML frontend.
. ${srcdir:=.}/diag.sh init
check_command_available openssl
export NUMMESSAGES=7
export PORT_RCVR_FILE="$RSYSLOG_DYNNAME.rcvr_port"
generate_conf
add_conf '
global( defaultNetstreamDriverCAFile="'$srcdir'/tls-certs/ca.pem"
	defaultNetstreamDriverCertFile="'$srcdir'/tls-certs/cert.pem"
	defaultNetstreamDriverKeyFile="'$srcdir'/tls-certs/key.pem")
'
if [ "${USE_YAML:-no}" = "yes" ]; then
	cat > "$RSYSLOG_DYNNAME.yaml" <<YAMLEOF
modules:
  - load: "../plugins/imdtls/.libs/imdtls"
    tls.AuthMode: anon

inputs:
  - type: imdtls
    port: "0"
    listenPortFileName: "$PORT_RCVR_FILE"
YAMLEOF
	add_conf '
include(file="'$RSYSLOG_DYNNAME'.yaml")
'
else
	add_conf '
module(load="../plugins/imdtls/.libs/imdtls" tls.AuthMode="anon")
input(type="imdtls" port="0" listenPortFileName="'$PORT_RCVR_FILE'")
'
fi
add_conf '
template(name="outfmt" type="string" string="%msg:F,58:2%\n")
if $msg contains "msgnum:" then
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
'
startup
assign_file_content PORT_RCVR "$PORT_RCVR_FILE"

sent=0
log_msg() {
	printf '<167>Mar  1 01:00:00 172.20.245.8 tag msgnum:%08d:\n' $sent >&3
	sent=$(( sent + 1 ))
	wait_file_lines "$RSYSLOG_OUT_LOG" $sent 100
}

mkfifo "$RSYSLOG_DYNNAME.fifo"
openssl s_client -dtls1_2 -connect "127.0.0.1:$PORT_RCVR" \
	< "$RSYSLOG_DYNNAME.fifo" > "$RSYSLOG_DYNNAME.client.log" 2>&1 &
client_pid=$!
exec 3> "$RSYSLOG_DYNNAME.fifo"
log_msg
for i in 1 2 3; do
	peer_log="$RSYSLOG_DYNNAME.peer$i.log"
	mkfifo "$RSYSLOG_DYNNAME.peer$i"
	timeout 60 openssl s_client -dtls1_2 -connect "127.0.0.1:$PORT_RCVR" \
		< "$RSYSLOG_DYNNAME.peer$i" > "$peer_log" 2>&1 3>&- &
	peer_pid=$!
	exec 4> "$RSYSLOG_DYNNAME.peer$i"
	# the client accepts commands once it has reported the session
	wait_content "Verify return code" "$peer_log"
	echo R >&4
	wait $peer_pid
	exec 4>&-
	if ! grep -qi "no renegotiation" "$peer_log"; then
		cat "$peer_log"
		kill $client_pid
		shutdown_when_empty
		wait_shutdown
		echo "SKIP: the openssl tool did not end the session with an alert"
		skip_test
	fi
	./msleep 500
	# the first message makes imdtls read until no data is left, the second one
	# shows whether the session survived that
	log_msg
	log_msg
done
exec 3>&-
wait $client_pid
shutdown_when_empty
wait_shutdown
seq_check
exit_test
