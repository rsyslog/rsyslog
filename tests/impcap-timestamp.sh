#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Wait for the first captured packet so shutdown cannot race file input.
# Its timestamp must include fractional seconds and the complete UTC offset.
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
module(load="../contrib/impcap/.libs/impcap")
template(name="ts" type="string" string="%$!impcap!timestamp%\n")
input(type="impcap" file="'$srcdir'/http.cap")
if $!impcap!ID == 1 then action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="ts")
'
startup
wait_file_lines "$RSYSLOG_OUT_LOG" 1
shutdown_when_empty
wait_shutdown
export EXPECTED='2004-10-29T05:21:00.402416+00:00'
cmp_exact
exit_test
