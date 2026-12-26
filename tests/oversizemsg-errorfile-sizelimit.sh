#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# Verify the global oversizemsg.errorfile.rotation.sizelimit: when appending an
# oversize record would make the oversize error file grow beyond the limit, the
# file is discarded (truncated to zero) and writing starts anew.
#
# Setup: global maxMessageSize=230, so every ~450 byte tcpflood message is
# oversize and yields one JSON record (well below 1 KiB) in the error file.
# The limit is 2k; 20 messages are sent in one session, in order.
# Oracle: after shutdown the error file is not larger than the limit, it holds
# the last message (msgnum 19) but not the first one (msgnum 0), and rsyslog
# reported the discard via its informational message. Without the limit the
# file would hold all 20 records (> 10 KiB), so each check fails then.
# rsyslog's own oversize messages go to the global error file, too. Warnings from
# the config load are not yet cut to maxMessageSize, and the main thread may
# write them after the last test message, which is then discarded. The
# insecure-default warnings for plain TCP are that long, so they are turned off
# with compatibility.defaults.secure.
. ${srcdir:=.}/diag.sh init
require_plugin imtcp
generate_conf
add_conf '
global(compatibility.defaults.secure="backward-compatible"
	maxMessageSize="230"
	oversizemsg.errorfile="'$RSYSLOG_DYNNAME'.oversize.log"
	oversizemsg.errorfile.rotation.sizelimit="2k"
	oversizemsg.report="off" oversizemsg.input.mode="truncate")
module(load="../plugins/imtcp/.libs/imtcp")
input(type="imtcp" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port" address="127.0.0.1")

template(name="outfmt" type="string" string="%msg%\n")
action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
'
startup
tcpflood -m20 -d400
shutdown_when_empty
wait_shutdown

size=$(wc -c < $RSYSLOG_DYNNAME.oversize.log)
if [ "$size" -gt 2048 ]; then
	echo "FAIL: oversize error file has $size bytes, limit is 2048"
	error_exit 1
fi
content_check 'msgnum:00000019:' $RSYSLOG_DYNNAME.oversize.log
check_not_present 'msgnum:00000000:' $RSYSLOG_DYNNAME.oversize.log
content_check 'reached its size limit of 2048 bytes' $RSYSLOG_OUT_LOG
exit_test
