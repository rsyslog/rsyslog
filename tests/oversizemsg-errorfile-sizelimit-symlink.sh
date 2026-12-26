#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# Verify that oversizemsg.errorfile.rotation.sizelimit only discards the file
# the operator configured: if the configured path is a symbolic link, the
# link target is never truncated.
#
# Setup: global maxMessageSize=230, so every ~450 byte tcpflood message is
# oversize and yields one JSON record (about 850 bytes). The configured error
# file is a symlink to a separate target file; the limit is 2k; 10 messages
# are sent.
# Oracle: the target keeps all 10 records (it is appended to as without a
# limit, so it holds msgnum 0 and is larger than 2048 bytes), and rsyslog
# reports exactly once that the limit is not enforced for this file. If the
# target were truncated, msgnum 0 would be missing and the file would stay
# below the limit.
. ${srcdir:=.}/diag.sh init
require_plugin imtcp
touch $RSYSLOG_DYNNAME.target.log
ln -s $RSYSLOG_DYNNAME.target.log $RSYSLOG_DYNNAME.oversize.log
generate_conf
add_conf '
global(maxMessageSize="230"
	oversizemsg.errorfile="'$RSYSLOG_DYNNAME'.oversize.log"
	oversizemsg.errorfile.rotation.sizelimit="2k"
	oversizemsg.report="off" oversizemsg.input.mode="truncate")
module(load="../plugins/imtcp/.libs/imtcp")
input(type="imtcp" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port" address="127.0.0.1")

template(name="outfmt" type="string" string="%msg%\n")
action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
'
startup
tcpflood -m10 -d400
shutdown_when_empty
wait_shutdown

size=$(wc -c < $RSYSLOG_DYNNAME.target.log)
if [ "$size" -le 2048 ]; then
	echo "FAIL: symlink target has only $size bytes, it must not be truncated"
	error_exit 1
fi
content_check 'msgnum:00000000:' $RSYSLOG_DYNNAME.target.log
content_check 'msgnum:00000009:' $RSYSLOG_DYNNAME.target.log
nwarn=$(grep -c 'is not discarded because the path is not a regular file or is a symbolic link' $RSYSLOG_OUT_LOG)
if [ "$nwarn" != "1" ]; then
	echo "FAIL: expected exactly one not-discarded report, got $nwarn"
	cat $RSYSLOG_OUT_LOG
	error_exit 1
fi
exit_test
