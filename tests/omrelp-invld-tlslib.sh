#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Require the invalid TLS library diagnostic before and after shutdown.
# addd 2019-02-09 by RGerhards, released under ASL 2.0
. ${srcdir:=.}/diag.sh init
require_relpEngineSetTLSLibByName
generate_conf
add_conf '
module(load="../plugins/omrelp/.libs/omrelp" tls.tlslib="invalid-tlslib-name")

action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
'
startup
wait_content "omrelp.*invalid-tlslib-name.*not accepted"
shutdown_when_empty
wait_shutdown
content_check --regex "omrelp.*invalid-tlslib-name.*not accepted"
exit_test
