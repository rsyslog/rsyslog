#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# Verify the per-input oversizemsg.errorfile.rotation.sizelimit of imtcp and the
# rule for an error file shared by inputs with different limits.
#
# Setup: global maxMessageSize=230, so every ~450 byte tcpflood message is
# oversize and yields one JSON record (about 850 bytes) in the error file. Two
# inputs write to the SAME per-input error file: "limited" sets a limit of 2k,
# "unlimited" explicitly sets 0 (no limit). The global setting has no limit.
# 10 messages go to "limited" first, then 10 to "unlimited". The second batch
# is only sent after the output shows the last "limited" message, and shutdown
# waits for the last "unlimited" one: imtcp writes the oversize record before
# it submits the message, so this orders all "limited" records before all
# "unlimited" ones in the shared file (tcpflood completion alone does not).
# Oracle: the smallest non-zero limit seen for the shared file is enforced, so
# the writes of "unlimited" must keep discarding the file: after shutdown it is
# not larger than 2048 bytes, holds the last "unlimited" message (msgnum 9 sent
# to that input) and no "limited" record. rsyslog must also warn once that the
# file is used with different limits. Without per-input limit handling the file
# would hold all 20 records (about 17 KiB).
. ${srcdir:=.}/diag.sh init
require_plugin imtcp
generate_conf
add_conf '
global(maxMessageSize="230")
module(load="../plugins/imtcp/.libs/imtcp")
input(type="imtcp" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.port1" name="limited" address="127.0.0.1"
	oversizemsg.errorfile="'$RSYSLOG_DYNNAME'.oversize.log" oversizemsg.errorfile.rotation.sizelimit="2k"
	oversizemsg.report="off" oversizemsg.input.mode="truncate")
input(type="imtcp" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.port2" name="unlimited" address="127.0.0.1"
	oversizemsg.errorfile="'$RSYSLOG_DYNNAME'.oversize.log" oversizemsg.errorfile.rotation.sizelimit="0"
	oversizemsg.report="off" oversizemsg.input.mode="truncate")

template(name="outfmt" type="string" string="%inputname%|%msg%\n")
action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
'
startup
assign_tcpflood_port "$RSYSLOG_DYNNAME.port1"
assign_tcpflood_port2 "$RSYSLOG_DYNNAME.port2"
tcpflood -p$TCPFLOOD_PORT -m10 -d400
wait_content '^limited|.*msgnum:00000009:'
tcpflood -p$TCPFLOOD_PORT2 -m10 -d400
wait_content '^unlimited|.*msgnum:00000009:'
shutdown_when_empty
wait_shutdown

size=$(wc -c < $RSYSLOG_DYNNAME.oversize.log)
if [ "$size" -gt 2048 ]; then
	echo "FAIL: shared oversize error file has $size bytes, smallest limit is 2048"
	error_exit 1
fi
content_check '"inputname": "unlimited"' $RSYSLOG_DYNNAME.oversize.log
content_check 'msgnum:00000009:' $RSYSLOG_DYNNAME.oversize.log
check_not_present '"inputname": "limited"' $RSYSLOG_DYNNAME.oversize.log
content_check 'is used with different oversizemsg.errorfile.rotation.sizelimit values' $RSYSLOG_OUT_LOG
nwarn=$(grep -c 'is used with different oversizemsg.errorfile.rotation.sizelimit values' $RSYSLOG_OUT_LOG)
if [ "$nwarn" != "1" ]; then
	echo "FAIL: expected exactly one shared-limit warning, got $nwarn"
	error_exit 1
fi
exit_test
