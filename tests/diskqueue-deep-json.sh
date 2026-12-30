#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Check that message variables nested deeper than the JSON parser's input
# limit survive a disk queue. parse_json() accepts a value inside 31 nested
# objects, the most the parser takes; stored below $!data and $.data this
# makes $! and $. one level deeper, which the queue must write and read back.
# Each message is rendered behind an action queue with the innermost value and
# with variables the configuration set itself; exact output equality is the
# oracle. Lost variables or a discarded message change the output.
# This file is part of the rsyslog project, released under ASL 2.0
. ${srcdir:=.}/diag.sh init
export NUMMESSAGES=10
QUEUE_TYPE=${QUEUE_TYPE:-disk}
DEEP_JSON='{"leaf":"deep"}'
DEEP_PATH='leaf'
for i in $(seq 1 30); do
	DEEP_JSON='{"n":'"$DEEP_JSON"'}'
	DEEP_PATH='n!'$DEEP_PATH
done
# the value goes into a RainerScript string constant
DEEP_JSON=$(printf '%s' "$DEEP_JSON" | sed 's/"/\\"/g')
generate_conf
add_conf '
global(workDirectory="'$RSYSLOG_DYNNAME.spool'")
template(name="outfmt" type="string"
	string="%msg:F,58:2% %$!sender% %$!data!'$DEEP_PATH'% %$.sender% %$.data!'$DEEP_PATH'%\n")

set $.ret = parse_json("'"$DEEP_JSON"'", "\$!data");
set $.ret = parse_json("'"$DEEP_JSON"'", "\$.data");
set $!sender = "global";
set $.sender = "local";
if $msg contains "msgnum" then
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt"
	       queue.type="'$QUEUE_TYPE'" queue.filename="rsyslog-act1")
'
startup
injectmsg
shutdown_when_empty
wait_shutdown
EXPECTED=$(for i in $(seq 0 $((NUMMESSAGES - 1))); do
	printf '%08d global deep local deep\n' "$i"
done)
export EXPECTED
cmp_exact
exit_test
