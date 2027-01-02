#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Checks that tocef() does not let a CR or LF from message content through
# in a header field. One JSON message is sent whose fields, once decoded by
# parse_json(), hold a LF in the event class id (which has its own escaper),
# CR LF in the name and a CR in the severity, and a LF in an extension value.
# Pass: the output file is exactly one CEF record in which each header line
# break is a space and the extension one is the two characters \n. Without
# the header handling the record is split over several lines, the second of
# which starts with "CEF:0|", and the exact comparison fails.
# This file is part of the rsyslog project, released under ASL 2.0
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
module(load="../plugins/imtcp/.libs/imtcp")
input(type="imtcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port")
template(name="outfmt" type="string" string="%$!cef%\n")

local4.* {
	set $.ret = parse_json($msg, "\$!evt");
	set $!cef = tocef("0", "Example", "gateway", "1.0",
			  $!evt!id, $!evt!name, $!evt!severity,
			  "msg=" & cef_ext_escape($!evt!detail));
	action(type="omfile" file=`echo $RSYSLOG_OUT_LOG` template="outfmt")
}
'
startup
# The message itself holds no control character, only JSON escapes, so the
# control character escaping done on reception does not alter it.
tcpflood -m1 -M '<167>Mar  6 16:57:54 172.20.245.8 test: {"id": "100\nCEF:0", "name": "OtherVendor\r\nCEF:0", "severity": "High\r", "detail": "1.0|4242|Admin login succeeded|10|\nnext"}'
shutdown_when_empty
wait_shutdown
export EXPECTED='CEF:0|Example|gateway|1.0|100 CEF:0|OtherVendor  CEF:0|High |msg=1.0|4242|Admin login succeeded|10|\nnext'
cmp_exact $RSYSLOG_OUT_LOG
exit_test
