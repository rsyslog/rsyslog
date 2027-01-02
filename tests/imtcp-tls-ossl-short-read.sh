#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Checks that a TLS record which the TLS library returns in two parts reaches
# imtcp complete and without any other data in it.
#
# A preloaded fixture shortens the first read of a record to 1000 bytes. The
# messages carry 3000 bytes of extra data, so the driver must fetch the rest
# with its second read and put it directly behind the first part.
#
# Oracle: the marker file proves that the fixture left data pending. seq_check -E
# then checks that each message arrived once and that its extra data has the
# announced length; bytes missing from or inserted into a record break that.
#
# The files imtcp-tls-gtls-short-read.sh and yaml-imtcp-tls-*-short-read.sh run
# this one for the GnuTLS driver and with a YAML config.
. ${srcdir:=.}/diag.sh init
skip_platform "AIX" "test requires shared-library interposition"
skip_platform "Darwin" "test uses ELF LD_PRELOAD interposition"
skip_platform "SunOS" "test uses ELF LD_PRELOAD interposition"
skip_ASAN "LD_PRELOAD conflicts with ASan runtime load order"
DRIVER="${SHORT_READ_DRIVER:-ossl}"
export NUMMESSAGES=2000
export QUEUE_EMPTY_CHECK_FUNC=wait_file_lines
export OVERRIDE_TLS_SHORT_READ_MARKER="$PWD/$RSYSLOG_DYNNAME.short-read"
if [ "${SHORT_READ_YAML:-NO}" = "YES" ]; then
	require_yaml_support
	generate_conf --yaml-only
	add_yaml_conf 'global:'
	add_yaml_conf '  defaultNetstreamDriverCAFile: "'$srcdir'/tls-certs/ca.pem"'
	add_yaml_conf '  defaultNetstreamDriverCertFile: "'$srcdir'/tls-certs/cert.pem"'
	add_yaml_conf '  defaultNetstreamDriverKeyFile: "'$srcdir'/tls-certs/key.pem"'
	add_yaml_conf 'modules:'
	add_yaml_conf '  - load: "../plugins/imtcp/.libs/imtcp"'
	add_yaml_conf '    StreamDriver.Name: "'$DRIVER'"'
	add_yaml_conf '    StreamDriver.Mode: "1"'
	add_yaml_conf '    StreamDriver.AuthMode: "anon"'
	add_yaml_conf 'templates:'
	add_yaml_conf '  - name: outfmt'
	add_yaml_conf '    type: string'
	add_yaml_conf '    string: "%msg:F,58:2%,%msg:F,58:3%,%msg:F,58:4%\n"'
	add_yaml_conf 'inputs:'
	add_yaml_conf '  - type: imtcp'
	add_yaml_conf '    address: "127.0.0.1"'
	add_yaml_conf '    port: "0"'
	add_yaml_conf '    listenPortFileName: "'$RSYSLOG_DYNNAME'.tcpflood_port"'
	add_yaml_conf '    ruleset: "main"'
	add_yaml_conf 'rulesets:'
	add_yaml_conf '  - name: main'
	add_yaml_conf '    script: |'
	add_yaml_conf '      action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")'
else
	generate_conf
	add_conf '
global(defaultNetstreamDriverCAFile="'$srcdir'/tls-certs/ca.pem"
       defaultNetstreamDriverCertFile="'$srcdir'/tls-certs/cert.pem"
       defaultNetstreamDriverKeyFile="'$srcdir'/tls-certs/key.pem")
module(load="../plugins/imtcp/.libs/imtcp" StreamDriver.Name="'$DRIVER'"
       StreamDriver.Mode="1" StreamDriver.AuthMode="anon")
template(name="outfmt" type="string" string="%msg:F,58:2%,%msg:F,58:3%,%msg:F,58:4%\n")
input(type="imtcp" address="127.0.0.1" port="0"
      listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port" ruleset="main")
ruleset(name="main") {
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'
fi
export RSYSLOG_PRELOAD=".libs/liboverride_${DRIVER}_short_read.so"
startup
unset RSYSLOG_PRELOAD
tcpflood -p"$TCPFLOOD_PORT" -m"$NUMMESSAGES" -d3000 -Ttls -x"$srcdir/tls-certs/ca.pem" \
	-Z"$srcdir/tls-certs/cert.pem" -z"$srcdir/tls-certs/key.pem"
shutdown_when_empty
wait_shutdown
if [ ! -f "$OVERRIDE_TLS_SHORT_READ_MARKER" ]; then
	echo "FAIL: the fixture never left data pending, the test proved nothing"
	error_exit 1
fi
seq_check 0 $((NUMMESSAGES - 1)) -E
exit_test
