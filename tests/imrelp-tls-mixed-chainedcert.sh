#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# addd 2020-08-25 by alorbach, released under ASL 2.0
. ${srcdir:=.}/diag.sh init
require_relpEngineVersion "1.7.0"
# Intent: OpenSSL imrelp with a GnuTLS tcpflood client and certvalid must
# accept a client certificate file that contains a chain. Skipped on SunOS:
# the Solaris 11 builder rejects the chained client certificate during the handshake
# ("certificate verify failed"); root cause not analysed, see KNOWN_ISSUES.
# Trust the fixture CA explicitly on both peers; the chain sent by a peer is
# evidence to verify, not a local trust anchor. Ordered delivery is the oracle.
skip_platform "SunOS" "chained client certificate is rejected by the Solaris builder's librelp/OpenSSL, see KNOWN_ISSUES"
export NUMMESSAGES=1000

# uncomment for debugging support:
export RSYSLOG_DEBUG="debug nostdout noprintmutexaction"
export RSYSLOG_DEBUGLOG="log"
export TCPFLOOD_EXTRA_OPTS="-v" 

# Print Versions
echo "OpenSSL Version:"
openssl version

echo "GnuTls Version:"
gnutls-cli --version

do_skip=0
generate_conf
hold_listener_port TCPFLOOD_PORT
add_conf '
# uncomment for debugging support:
# $DebugFile debug.log
# $DebugLevel 2

module(	load="../plugins/imrelp/.libs/imrelp"
	tls.tlslib="openssl"
)
input(type="imrelp" port="'$TCPFLOOD_PORT'" 
		tls="on"
		tls.mycert="'$srcdir'/tls-certs/certchained.pem"
		tls.cacert="'$srcdir'/tls-certs/ca.pem"
		tls.myprivkey="'$srcdir'/tls-certs/key.pem"
		tls.authmode="certvalid"
		tls.permittedpeer="rsyslog")

template(name="outfmt" type="string" string="%msg:F,58:2%\n")
:msg, contains, "msgnum:" action(type="omfile" template="outfmt"
			         file=`echo $RSYSLOG_OUT_LOG`)
'

startup
tcpflood -u gnutls -Trelp-tls -acertvalid -p"$TCPFLOOD_PORT" -m"$NUMMESSAGES" -x "$srcdir/tls-certs/ca.pem" -z "$srcdir/tls-certs/key.pem" -Z "$srcdir/tls-certs/certchained.pem" -Ersyslog 2> "$RSYSLOG_DYNNAME.tcpflood"
cat -n $RSYSLOG_DYNNAME.tcpflood
shutdown_when_empty
wait_shutdown

# uncomment for debugging support:
# cat debug.log

if [ $do_skip -eq 1 ]; then
	skip_test
fi
seq_check
exit_test
