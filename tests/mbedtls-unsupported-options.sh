#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# Request unsupported settings through the imtcp and omfwd configuration paths.
# Each option must produce its own backend diagnostic. A local file action
# confirms that the same daemon still processes the injected control record.
# The backend rejects these options before attempting a connection to port 9.
. "${srcdir:=.}/diag.sh" init

generate_conf
add_conf 'global(processInternalMessages="on")'
if [[ ${MBEDTLS_OPTION_CONFIG:-} == yaml ]]; then
    sed -e "s|@SRCDIR@|$srcdir|g" -e "s|@DYNNAME@|$RSYSLOG_DYNNAME|g" \
        "$srcdir/testsuites/yaml-mbedtls-unsupported-options.yaml" > "$TESTCONF_NM.yaml" || error_exit 1
    add_conf "include(file=\"$TESTCONF_NM.yaml\")"
else
    add_conf '
module(load="../plugins/imtcp/.libs/imtcp")
input(type="imtcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.ocsp_port" StreamDriver.Name="mbedtls"
    StreamDriver.Mode="1" StreamDriver.AuthMode="anon" StreamDriver.TlsRevocationCheck="on")
ruleset(name="options") {
    action(type="omfwd" protocol="tcp" target="127.0.0.1" port="9" StreamDriver="mbedtls"
        StreamDriverMode="1" StreamDriver.RemoteSNI="testbench.rsyslog.com")
    action(type="omfwd" protocol="tcp" target="127.0.0.1" port="9" StreamDriver="mbedtls"
        StreamDriverMode="1" StreamDriver.CAExtraFiles="'$srcdir'/tls-certs/ca.pem")
    action(type="omfwd" protocol="tcp" target="127.0.0.1" port="9" StreamDriver="mbedtls"
        StreamDriverMode="1" gnutlsPriorityString="NO-SUCH-SUITE")
}
'
fi
add_conf '
:syslogtag, contains, "rsyslogd" action(type="omfile" file="'$RSYSLOG_DYNNAME'.diagnostics")
if $msg contains "msgnum:" then {
    action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
    call options
}
'
startup
injectmsg 0 1
wait_file_lines "$RSYSLOG_OUT_LOG" 1
wait_content 'remote SNI setting not supported by mbedtls netstream driver' "$RSYSLOG_DYNNAME.diagnostics"
wait_content 'extra CA [Ff]iles setting not supported by mbedtls netstream driver' "$RSYSLOG_DYNNAME.diagnostics"
wait_content 'TLS revocation checking.*not supported by mbedtls netstream driver' "$RSYSLOG_DYNNAME.diagnostics"
wait_content 'NO-SUCH-SUITE' "$RSYSLOG_DYNNAME.diagnostics"
shutdown_when_empty
wait_shutdown
exit_test
