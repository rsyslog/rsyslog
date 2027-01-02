#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# With ssl="on", omrabbitmq must check the certificate of the broker by default,
# and must accept a correct one.
# Setup: a test CA issues a certificate for the DNS name "localhost". Another
# certificate is self-signed. Each action has its own TLS server
# (omrabbitmq-tls-stub.py), which records if the client sent data after the
# handshake. A client that refuses the certificate sends none.
# First run, default settings:
# - self:   self-signed certificate, no other setting: refused
# - ca:     ca_cert is the test CA, host="localhost": accepted
# - name:   the same with host="127.0.0.1", which is not in the certificate: refused
# - peer:   the same with verify_peer="on" set explicitly: refused, too
# - noname: the same as name, but with verify_hostname="off": accepted.
#           rabbitmq-c before 0.8 has one switch for both checks: refused there.
# - system: no ca_cert, the test CA is in the CA store of the system (set via
#           SSL_CERT_FILE): accepted. rabbitmq-c before 0.14 cannot use that
#           store; then rsyslogd must report that ca_cert is missing, and refuse.
# - off:    self-signed certificate, verify_peer="off": accepted. The name is
#           wrong, too, so this shows that verify_hostname follows verify_peer.
#           rabbitmq-c before 0.8 with OpenSSL always checks the certificate:
#           refused there.
# Second run, backward-compatible defaults: a self-signed certificate must be
# accepted (old), and verify_peer="on" alone must not check the name (oldpeer).
# rabbitmq-c before 0.8 refuses both, for the reasons above.
# Oracle: the first record of each server. The test waits for all records, so
# no timing is part of the verdict. The log must give the reason for the refusal.
. ${srcdir:=.}/diag.sh init
check_command_available openssl
check_command_available python3
D="$RSYSLOG_DYNNAME"
unverified="got-data"
if pkg-config --exists librabbitmq 2>/dev/null && ! pkg-config --atleast-version=0.8.0 librabbitmq; then
	# One switch for both checks, and with OpenSSL the certificate is always checked.
	unverified=refused
fi

{
	openssl req -x509 -newkey rsa:2048 -nodes -days 2 -subj "/CN=rsyslog test CA" \
		-keyout "$D.ca.key" -out "$D.ca.crt" &&
	openssl req -newkey rsa:2048 -nodes -subj "/CN=localhost" -keyout "$D.good.key" -out "$D.good.csr" &&
	printf 'subjectAltName=DNS:localhost\n' >"$D.ext" &&
	openssl x509 -req -in "$D.good.csr" -CA "$D.ca.crt" -CAkey "$D.ca.key" -CAcreateserial \
		-days 2 -extfile "$D.ext" -out "$D.good.crt" &&
	openssl req -x509 -newkey rsa:2048 -nodes -days 2 -subj "/CN=other.invalid" \
		-keyout "$D.self.key" -out "$D.self.crt"
} >"$D.openssl.log" 2>&1 || {
	cat "$D.openssl.log"
	error_exit 1 "cannot create the test certificates"
}

stubs=""
trap 'kill $stubs 2>/dev/null' EXIT
# stub <name> <certificate>
stub() {
	python3 "$srcdir/omrabbitmq-tls-stub.py" "$D.$1.port" "$D.$1.result" "$D.$2.crt" "$D.$2.key" &
	stubs="$stubs $!"
	wait_file_exists "$D.$1.port"
}
# add_action <name> <host> <other parameters>
add_action() {
	add_conf '
if $msg contains "msgnum:" then {
	action(type="omrabbitmq" host="'$2'" port="'"$(cat "$D.$1.port")"'" ssl="on" '"$3"'
		exchange="in" routing_key="r" user="u" password="p" action.resumeRetryCount="0")
}
'
}
# expect <name> <result>
expect() {
	local got
	got=$(head -n1 "$D.$1.result")
	echo "$1: $got"
	[ "$got" = "$2" ] || error_exit 1 "server '$1': expected '$2', but got '$got'"
}
begin_conf() {
	generate_conf
	add_conf '
global('"$1"')
module(load="../contrib/omrabbitmq/.libs/omrabbitmq")
if $syslogtag contains "rsyslogd" then action(type="omfile" file="'$D'.messages")
'
}
finish() {
	startup
	injectmsg 0 1
	for name in "$@"; do
		wait_file_exists "$D.$name.result"
	done
	shutdown_when_empty
	wait_shutdown
}

stub self self
stub ca good
stub name good
stub peer good
stub noname good
stub system good
stub off self
stub old self
stub oldpeer good

begin_conf 'processInternalMessages="on"'
add_action self localhost ''
add_action ca localhost 'ca_cert="'$D.ca.crt'"'
add_action name 127.0.0.1 'ca_cert="'$D.ca.crt'"'
add_action peer 127.0.0.1 'ca_cert="'$D.ca.crt'" verify_peer="on"'
add_action noname 127.0.0.1 'ca_cert="'$D.ca.crt'" verify_hostname="off"'
add_action system localhost ''
add_action off localhost 'verify_peer="off"'
export SSL_CERT_FILE="$PWD/$D.ca.crt"
finish self ca name peer noname system off
unset SSL_CERT_FILE
expect self refused
expect ca got-data
expect name refused
expect peer refused
expect noname "$unverified"
if grep -q "ca_cert is not set" "$D.messages"; then
	expect system refused
else
	expect system got-data
fi
expect off "$unverified"
content_check "cannot connect to server localhost port $(cat "$D.self.port"):" "$D.messages"

begin_conf 'processInternalMessages="on" compatibility.defaults.secure="backward-compatible"'
add_action old localhost ''
add_action oldpeer 127.0.0.1 'ca_cert="'$D.ca.crt'" verify_peer="on"'
finish old oldpeer
expect old "$unverified"
expect oldpeer "$unverified"
exit_test
