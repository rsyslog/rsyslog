#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
#
# endmsg.regex with a line that does not fit into maxMessageSize (128) and
# also ends its message. Two inputs read the same static file:
#   split   - discardTruncatedMsg="off": the part that fits is one message,
#             the rest of the line is a message of its own
#   discard - discardTruncatedMsg="on": the rest is dropped
# A further continuation line fills the limit exactly (4 + 2 + 122 = 128
# bytes): the message is complete without a leftover, so the next line
# starts a fresh message ("split") or is dropped as the rest of the full
# message ("discard"); before the fix an empty leftover made the next
# message start with the "\n" escape.
# Regression check: up to 2026-11 the first part was lost in "split" mode,
# and in "discard" mode the dropped rest was glued to the next message.
# Oracle: exact comparison of each output once it has the expected number
# of lines (wait_file_lines); the input is static, so there is no race.
. ${srcdir:=.}/diag.sh init
require_plugin imfile
generate_conf
add_conf '
global(workDirectory="'${RSYSLOG_DYNNAME}'.spool" maxMessageSize="128")
module(load="../plugins/imfile/.libs/imfile")
template(name="outfmt" type="string" string="%rawmsg%\n")
'
X=$(printf 'x%.0s' $(seq 1 200))
Y=$(printf 'y%.0s' $(seq 1 117))
for v in split discard; do
	case $v in
	split)   p='discardTruncatedMsg="off"';;
	discard) p='discardTruncatedMsg="on"';;
	esac
	add_conf '
input(type="imfile" File="./'$RSYSLOG_DYNNAME'.input.'$v'" Tag="file:" endmsg.regex="END$"
      msgDiscardingError="off" '"$p"' ruleset="'$v'")
ruleset(name="'$v'") { action(type="omfile" file="'$RSYSLOG_DYNNAME'.out.'$v'" template="outfmt") }
'
	printf 'one a\none b END\ntwo a\ntwo %s END\nthree a END\n' "$X" > $RSYSLOG_DYNNAME.input.$v
	printf 'four\nfour %s\nfive END\nsix END\n' "$Y" >> $RSYSLOG_DYNNAME.input.$v
done
startup
wait_file_lines $RSYSLOG_DYNNAME.out.split 7
wait_file_lines $RSYSLOG_DYNNAME.out.discard 5
shutdown_when_empty
wait_shutdown

# "two a" + "\n" (escape) + "two " leave 117 of the 200 x for the first part
HEAD="two a\\ntwo $(printf 'x%.0s' $(seq 1 117))"
TAIL="$(printf 'x%.0s' $(seq 1 83)) END"
EXACT="four\\nfour $Y"
export EXPECTED="one a\\none b END
$HEAD
$TAIL
three a END
$EXACT
five END
six END"
cmp_exact $RSYSLOG_DYNNAME.out.split
export EXPECTED="one a\\none b END
$HEAD
three a END
$EXACT
six END"
cmp_exact $RSYSLOG_DYNNAME.out.discard
exit_test
