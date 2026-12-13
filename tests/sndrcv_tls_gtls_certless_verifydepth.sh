#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Intent: with the gtls driver, StreamDriver.TlsVerifyDepth must also apply to
# a client that has only a CA file and no certificate of its own.
# The receiver sends a chain with three intermediate CAs. The sender has two
# actions to the same receiver: one with depth 2, which is too small for this
# chain, and one with depth 6.
# Oracle: the action with depth 6 delivers all messages, so chain, CA file and
# receiver are fine. The action with depth 2 reports GnuTLS error -101 (a
# constraint limit was reached), and none of its messages arrive. Before the fix the depth
# was ignored without a client certificate: there was no such report, and the
# receiver got the messages of both actions.
# wait_content waits for the report with the usual test timeout; no other
# timing is part of the verdict.
. ${srcdir:=.}/diag.sh init
check_command_available openssl
export NUMMESSAGES=100
CERTDIR="$RSYSLOG_DYNNAME.certwork"
mkdir -p "$CERTDIR"

printf '%s\n' 'basicConstraints=critical,CA:true' 'keyUsage=critical,cRLSign,keyCertSign' > "$CERTDIR/ca.ext"
printf '%s\n' 'basicConstraints=CA:false' 'extendedKeyUsage=serverAuth' > "$CERTDIR/leaf.ext"

# mkcert NAME ISSUER EXTFILE: create NAME.pem, signed by ISSUER (or by itself)
mkcert() {
	openssl req -new -newkey rsa:2048 -nodes -keyout "$CERTDIR/$1.key" -out "$CERTDIR/$1.csr" \
		-subj "/O=rsyslog test/CN=$1" >/dev/null 2>&1 || error_exit 1
	if [ "$1" = "$2" ]; then
		signer=(-signkey "$CERTDIR/$1.key")
	else
		signer=(-CA "$CERTDIR/$2.pem" -CAkey "$CERTDIR/$2.key" -set_serial "$RANDOM")
	fi
	openssl x509 -req -in "$CERTDIR/$1.csr" "${signer[@]}" -days 30 -extfile "$CERTDIR/$3.ext" \
		-out "$CERTDIR/$1.pem" >/dev/null 2>&1 || error_exit 1
}
mkcert root root ca
mkcert int1 root ca
mkcert int2 int1 ca
mkcert int3 int2 ca
mkcert server int3 leaf
cat "$CERTDIR"/{server,int3,int2,int1}.pem > "$CERTDIR/chain.pem"

generate_conf
add_conf '
global(defaultNetstreamDriverCAFile="'$CERTDIR/root.pem'"
	defaultNetstreamDriverCertFile="'$CERTDIR/chain.pem'"
	defaultNetstreamDriverKeyFile="'$CERTDIR/server.key'"
	defaultNetstreamDriver="gtls")
module(load="../plugins/imtcp/.libs/imtcp" StreamDriver.Name="gtls"
	StreamDriver.Mode="1" StreamDriver.AuthMode="anon")
input(type="imtcp" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.rcvr_port")
template(name="outfmt" type="string" string="%msg%\n")
if $msg contains "DEPTH" then {
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'
startup
assign_file_content PORT_RCVR "$RSYSLOG_DYNNAME.rcvr_port"

generate_conf 2
add_conf '
global(defaultNetstreamDriverCAFile="'$CERTDIR/root.pem'")
template(name="low" type="string" string="<13>Dec 30 12:00:00 host tag: DEPTH2 %msg%\n")
template(name="high" type="string" string="<13>Dec 30 12:00:00 host tag: DEPTH6 %msg%\n")
if $msg contains "msgnum:" then {
	action(type="omfwd" protocol="tcp" target="127.0.0.1" port="'$PORT_RCVR'" template="low"
		StreamDriver="gtls" StreamDriverMode="1" StreamDriverAuthMode="x509/certvalid"
		StreamDriver.TlsVerifyDepth="2")
	action(type="omfwd" protocol="tcp" target="127.0.0.1" port="'$PORT_RCVR'" template="high"
		StreamDriver="gtls" StreamDriverMode="1" StreamDriverAuthMode="x509/certvalid"
		StreamDriver.TlsVerifyDepth="6")
} else {
	action(type="omfile" file="'$RSYSLOG2_OUT_LOG'")
}
' 2
startup 2
injectmsg2 0 $NUMMESSAGES
wait_content "GnuTLS error -101" "$RSYSLOG2_OUT_LOG"
wait_file_lines "$RSYSLOG_OUT_LOG" $NUMMESSAGES
shutdown_when_empty 2
wait_shutdown 2
shutdown_when_empty
wait_shutdown

check_not_present "DEPTH2" "$RSYSLOG_OUT_LOG"
content_count_check "DEPTH6" $NUMMESSAGES "$RSYSLOG_OUT_LOG"
exit_test
