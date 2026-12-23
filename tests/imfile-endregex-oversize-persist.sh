#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
#
# endmsg.regex: when a line is too long for maxMessageSize and also ends
# its message, the part that fits is emitted and the rest of the line is
# kept as a complete message of its own, emitted by the next read. That
# "complete" mark must survive a restart via the imfile state file;
# without it the kept rest would be glued to the following message.
# The state is set up by hand (first run, then edit of the state file),
# because the window between the two emissions cannot be hit reliably.
# Oracle: exact output after the second run; static input, no race.
. ${srcdir:=.}/diag.sh init
require_plugin imfile
generate_conf
add_conf '
global(workDirectory="'${RSYSLOG_DYNNAME}'.spool")
module(load="../plugins/imfile/.libs/imfile")
template(name="outfmt" type="string" string="%rawmsg%\n")
input(type="imfile" File="./'$RSYSLOG_DYNNAME'.input" Tag="file:" endmsg.regex="END$" ruleset="out")
ruleset(name="out") { action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt") }
'
printf 'a END\n' > $RSYSLOG_DYNNAME.input
startup
wait_file_lines $RSYSLOG_OUT_LOG 1
shutdown_when_empty
wait_shutdown

statefile=$(ls $RSYSLOG_DYNNAME.spool/imfile-state:* 2>/dev/null | head -n1)
if [ -z "$statefile" ]; then
	echo "FAIL: no imfile state file found"
	error_exit 1
fi
$PYTHON - "$statefile" <<'PY'
import json, sys
p = sys.argv[1]
with open(p) as f:
    st = json.load(f)
st["prev_msg_segment"] = "TAIL END"
st["prev_msg_segment_complete"] = True
with open(p, "w") as f:
    json.dump(st, f)
PY
printf 'b\nb END\n' >> $RSYSLOG_DYNNAME.input

startup
wait_file_lines $RSYSLOG_OUT_LOG 3
shutdown_when_empty
wait_shutdown
export EXPECTED='a END
TAIL END
b\nb END'
cmp_exact
exit_test
