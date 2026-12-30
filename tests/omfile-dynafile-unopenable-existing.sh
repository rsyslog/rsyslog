#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Checks that a dynafile name which exists but cannot be opened (a directory)
# costs only the messages written to that name. omfile opens streams lazily, so
# the open error shows up when the next message switches to another file and
# the previous one is flushed; that next message must still be written.
# The action queue hands all messages to omfile in one transaction. The test
# passes if every message for a regular file is in its file (seq_check) and
# fails if one is missing.
#
# This file is part of the rsyslog project, released under ASL 2.0
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
template(name="outfmt" type="string" string="%msg:F,58:3%\n")
template(name="dynfile" type="string" string="%msg:F,58:2%.log") # complete name is in message
local0.* action(type="omfile" dynaFile="dynfile" template="outfmt"
		queue.type="linkedList"
		queue.minDequeueBatchSize="7"
		queue.minDequeueBatchSize.timeout="10000")
'
mkdir "$RSYSLOG_DYNNAME.isdir.log"
startup
cat > "$RSYSLOG_DYNNAME.input" <<EOF
<129>Mar 10 01:00:00 172.20.245.8 tag msg:$RSYSLOG_DYNNAME.out.0:0
<129>Mar 10 01:00:00 172.20.245.8 tag msg:$RSYSLOG_DYNNAME.isdir:boom
<129>Mar 10 01:00:00 172.20.245.8 tag msg:$RSYSLOG_DYNNAME.out.1:1
<129>Mar 10 01:00:00 172.20.245.8 tag msg:$RSYSLOG_DYNNAME.out.1:2
<129>Mar 10 01:00:00 172.20.245.8 tag msg:$RSYSLOG_DYNNAME.isdir:boom
<129>Mar 10 01:00:00 172.20.245.8 tag msg:$RSYSLOG_DYNNAME.out.0:3
<129>Mar 10 01:00:00 172.20.245.8 tag msg:$RSYSLOG_DYNNAME.out.0:4
EOF
injectmsg_file "$RSYSLOG_DYNNAME.input"
shutdown_when_empty
wait_shutdown
cat "$RSYSLOG_DYNNAME.out.0.log" "$RSYSLOG_DYNNAME.out.1.log" > $RSYSLOG_OUT_LOG
seq_check 0 4
exit_test
