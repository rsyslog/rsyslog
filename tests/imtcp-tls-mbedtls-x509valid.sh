#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Developed by Adiscon GmbH for the rsyslog testbench.
# Licensed under the Apache License, Version 2.0. See COPYING.ASL20.
#
# imtcp with the mbedTLS stream driver in x509/certvalid mode must accept a
# client whose certificate chains to the configured CA. Oracle: tcpflood sends
# NUMMESSAGES messages over TLS; after the queue drains (wait_file_lines) the
# output must hold the complete sequence (seq_check). No timing assumptions.
. ${srcdir:=.}/diag.sh init
export NUMMESSAGES=10000
tls_dir="$srcdir/tls-certs"

generate_conf
add_conf '
global(defaultNetstreamDriverCAFile="'$tls_dir'/ca.pem"
       defaultNetstreamDriverCertFile="'$tls_dir'/cert.pem"
       defaultNetstreamDriverKeyFile="'$tls_dir'/key.pem")

module(load="../plugins/imtcp/.libs/imtcp" StreamDriver.Name="mbedtls"
       StreamDriver.Mode="1" StreamDriver.AuthMode="x509/certvalid")
input(type="imtcp" address="127.0.0.1" port="0"
      listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port")

template(name="outfmt" type="string" string="%msg:F,58:2%\n")
if $msg contains "msgnum:" then {
	action(type="omfile" template="outfmt" file=`echo $RSYSLOG_OUT_LOG`)
}
'
startup
tcpflood -p'$TCPFLOOD_PORT' -m$NUMMESSAGES -Ttls -x$tls_dir/ca.pem -Z$tls_dir/cert.pem -z$tls_dir/key.pem
wait_file_lines
shutdown_when_empty
wait_shutdown
seq_check
exit_test
