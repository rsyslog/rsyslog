#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# imczmq and omczmq with authtype="CURVECLIENT" pass the server's public key to
# the socket. They read it from the loaded server certificate, which must stay
# alive until the key has been applied (before, it was destroyed first and the
# key text was read from freed memory).
# Stimulus: an imczmq PULL input and an omczmq PUSH action, both CURVECLIENT
# with fixed test certificates, connect to unused local endpoints (connect is
# asynchronous, so no peer is needed: the key is applied at socket setup);
# rsyslog gets a message and shuts down. Oracle: clean startup and shutdown
# with abortOnUncleanConfig and inputStartupPolicy="require-all", and no
# certificate-load error in rsyslogd's own messages (the certificates are
# loaded at socket setup, after config validation); the sanitizer lanes
# report the old read of freed memory at socket setup.
# With CZMQ_CURVE_YAML=1 (yaml-czmq-curveclient-setup.sh) the modules, input
# and action are configured through the YAML frontend instead.
. ${srcdir:=.}/diag.sh init
[ -f ../contrib/omczmq/.libs/omczmq.so ] || skip_test "omczmq not built"
[ -f ../contrib/imczmq/.libs/imczmq.so ] || skip_test "imczmq not built"

# Fixed CURVE test key pairs (example keys from the ZeroMQ documentation).
write_cert() { # $1 file, $2 public key, $3 secret key (optional)
	printf 'curve\n    public-key = "%s"\n' "$2" > "$1"
	if [ -n "$3" ]; then
		printf 'curve\n    public-key = "%s"\n    secret-key = "%s"\n' "$2" "$3" > "$1_secret"
	fi
}
write_cert "$RSYSLOG_DYNNAME.server.cert" 'rq:rM>}U?@Lns47E1%kR.o@n%FcmmsL/@{H8]yf7'
write_cert "$RSYSLOG_DYNNAME.client.cert" 'Yne@$w-vo<fVvi]a<NY6T1ed:M$fCG*[IaLV{hID' \
	'D:)Q[IlAW!ahhC2ac:9*A}h:p?([4%wOTJ%JR%cs'
servercert="$PWD/$RSYSLOG_DYNNAME.server.cert"
clientcert="$PWD/$RSYSLOG_DYNNAME.client.cert"
inport=$(get_free_port)
outport=$(get_free_port)

generate_conf
if [ "${CZMQ_CURVE_YAML:-0}" = "1" ]; then
	cat > "${RSYSLOG_DYNNAME}.yaml" <<YAMLEOF
modules:
  - load: "../contrib/imczmq/.libs/imczmq"
    authtype: "CURVECLIENT"
    servercertpath: "${servercert}"
    clientcertpath: "${clientcert}"
  - load: "../contrib/omczmq/.libs/omczmq"
    authtype: "CURVECLIENT"
    servercertpath: "${servercert}"
    clientcertpath: "${clientcert}"

inputs:
  - type: imczmq
    socktype: "PULL"
    endpoints: ">tcp://127.0.0.1:${inport}"

rulesets:
  - name: czmq
    actions:
      - type: omczmq
        socktype: "PUSH"
        endpoints: ">tcp://127.0.0.1:${outport}"
        sendtimeout: "100"
YAMLEOF
	add_conf '
global(abortOnUncleanConfig="on" inputStartupPolicy="require-all")
include(file="'${RSYSLOG_DYNNAME}'.yaml")
if $msg contains "msgnum:" then call czmq
'
else
	add_conf '
global(abortOnUncleanConfig="on" inputStartupPolicy="require-all")
module(load="../contrib/imczmq/.libs/imczmq" authtype="CURVECLIENT"
       servercertpath="'$servercert'" clientcertpath="'$clientcert'")
module(load="../contrib/omczmq/.libs/omczmq" authtype="CURVECLIENT"
       servercertpath="'$servercert'" clientcertpath="'$clientcert'")
input(type="imczmq" socktype="PULL" endpoints=">tcp://127.0.0.1:'$inport'")
if $msg contains "msgnum:" then
	action(type="omczmq" socktype="PUSH" endpoints=">tcp://127.0.0.1:'$outport'"
	       sendtimeout="100")
'
fi
startup
injectmsg 0 1
shutdown_when_empty
wait_shutdown
check_not_present "could not load cert" "$RSYSLOG_DYNNAME.started"
exit_test
