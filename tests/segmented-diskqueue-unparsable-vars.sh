#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Check that a segmentedDisk queue does not drop a message because of the text
# its message variables ($!) are stored as. Three messages are copied into a
# ruleset queue: msgnum 0 carries a floating point number of 1e17, which a
# copied JSON tree used to write as the invalid "1e+17.0"; msgnum 1 carries a
# tree nested deeper than the JSON parser reads back; msgnum 2 is a control.
# The test passes if the queue's action writes all three messages in order and
# the number of msgnum 0 is still there as valid JSON. Before the fix the
# first two records were skipped as corrupt, so their lines were missing.
# This file is part of the rsyslog project, released under ASL 2.0.
. ${srcdir:=.}/diag.sh init
export NUMMESSAGES=3
DEEP_NAME=$(printf '!n%d' $(seq 1 40))
generate_conf
add_conf '
global(workDirectory="'$RSYSLOG_DYNNAME'.spool")
template(name="outfmt" type="string" string="%msg:F,58:2% amount=%$!amount%\n")

ruleset(name="viaqueue" queue.type="segmentedDisk" queue.filename="varq") {
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}

if $msg contains "msgnum:00000000:" then {
	set $.ret = parse_json("{\"amount\":1e+17}", "\$!");
} else if $msg contains "msgnum:00000001:" then {
	set $'$DEEP_NAME' = "leaf";
}
# calling a ruleset that has its own queue enqueues a copy of the message
if $msg contains "msgnum:" then
	call viaqueue
'
startup
injectmsg
# the queue keeps the order: once the control is written, the others were read
wait_content "00000002 amount="
shutdown_when_empty
wait_shutdown
export EXPECTED='00000000 amount=1e+17
00000001 amount=
00000002 amount='
cmp_exact
rm -rf "${RSYSLOG_DYNNAME}.spool"
exit_test
