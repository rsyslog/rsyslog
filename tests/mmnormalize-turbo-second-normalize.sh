#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
#
# Copyright 2026 Jérémie Jourdin.
#
# Two turbo mmnormalize actions on one message with the JSON tree
# materialized in between only for records ending in zero, so that both a
# materialized and a still unused first result are covered. The second result
# is merged into the existing
# tree with msgAddJSON semantics: keys from the first normalization survive
# and keys from the second are added (the colliding-key case, where the later
# normalization wins, is covered by the runtime_unit_turbo_msgdup check
# second_attach_merges_into_materialized_tree). Every record's %$!% line must
# carry exactly that key set with matching values.
# The rules do not begin with the space in front of "msgnum": the turbo parser of
# liblognorm 2.1.0 declines such a rule, the standard parser takes over, and a
# lost first result would not be noticed.
. ${srcdir:=.}/diag.sh init
require_plugin imtcp
require_plugin mmnormalize

export NUMMESSAGES="${NUMMESSAGES:-1000}"

generate_conf
add_conf '
module(load="../plugins/imtcp/.libs/imtcp")
module(load="../plugins/mmnormalize/.libs/mmnormalize")

input(type="imtcp" port="0"
	listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port"
	ruleset="normalize")

template(name="tree" type="string" string="%$!%\n")

ruleset(name="normalize") {
	action(type="mmnormalize" turbo="on"
		rule="rule=:%-:char-to:g%gnum:%num:char-to:\\x3a%:")
	if ($msg contains "0:") then set $.tree = $!;
	action(type="mmnormalize" turbo="on"
		rule="rule=:%-:char-to:g%gnum:%seq:char-to:\\x3a%:")
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="tree")
}
'
startup
tcpflood -m"$NUMMESSAGES"
shutdown_when_empty
wait_shutdown

lines=$(wc -l < "$RSYSLOG_OUT_LOG")
if [ "$lines" -ne "$NUMMESSAGES" ]; then
	printf 'expected %s tree lines, got %s\n' "$NUMMESSAGES" "$lines"
	error_exit 1
fi
# exactly two keys, same value, num from the first and seq from the second
# (no backreference: POSIX ERE has none, and BSD grep does not accept one).
# A tree line becomes "= num seq"; any other line gets a "!" prefix and fails.
sed -E -e 's/^\{ *"num": *"?([0-9]+)"?, *"seq": *"?([0-9]+)"? *\}$/= \1 \2/' \
	-e t -e 's/^/! /' "$RSYSLOG_OUT_LOG" > "$RSYSLOG_DYNNAME.pairs.log"
merged=$(awk 'NF == 3 && $1 == "=" && $2 "" == $3 "" { n++ } END { print n + 0 }' \
	"$RSYSLOG_DYNNAME.pairs.log")
if [ "$merged" -ne "$NUMMESSAGES" ]; then
	printf 'only %s of %s records carry the merged {num, seq} tree\n' \
		"$merged" "$NUMMESSAGES"
	awk '!(NF == 3 && $1 == "=" && $2 "" == $3 "")' "$RSYSLOG_DYNNAME.pairs.log" | head -n 3
	error_exit 1
fi
sed -E 's/^\{ *"num": *"?([0-9]+).*/\1/' "$RSYSLOG_OUT_LOG" > "$RSYSLOG_DYNNAME.num.log"
export SEQ_CHECK_FILE="$RSYSLOG_DYNNAME.num.log"
seq_check 0 $((NUMMESSAGES - 1))
exit_test
