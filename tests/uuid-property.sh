#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Checks the "uuid" message property: it is 32 upper-case hex digits,
# created on first use and then stable for the message (two references in
# one template and a reference from a second action give the same value),
# and different for different messages.
# Oracle: both output files are parsed after shutdown; the format is
# checked (32 characters, hex digits only; no regex interval, as mawk
# lacks it), stability by comparing the fields per line, and
# uniqueness by counting distinct values. No timing is involved.
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
template(name="twice" type="string" string="%uuid% %uuid%\n")
template(name="once" type="string" string="%uuid%\n")
:msg, contains, "msgnum:" {
	action(type="omfile" template="twice" file="'$RSYSLOG_OUT_LOG'")
	action(type="omfile" template="once" file="'$RSYSLOG_DYNNAME'.second")
}
'
startup
injectmsg 0 10
shutdown_when_empty
wait_shutdown

if ! awk 'NF != 2 || $1 != $2 || length($1) != 32 || $1 ~ /[^0-9A-F]/ { bad = 1; print "bad line: " $0 } END { exit bad }' "$RSYSLOG_OUT_LOG"; then
	error_exit 1
fi
if [ "$(wc -l < "$RSYSLOG_OUT_LOG")" -ne 10 ]; then
	echo "expected 10 lines"; cat "$RSYSLOG_OUT_LOG"; error_exit 1
fi
if [ "$(cut -d' ' -f1 "$RSYSLOG_OUT_LOG" | sort -u | wc -l)" -ne 10 ]; then
	echo "uuid values are not unique per message"; cat "$RSYSLOG_OUT_LOG"; error_exit 1
fi
if ! cut -d' ' -f1 "$RSYSLOG_OUT_LOG" | cmp -s - "$RSYSLOG_DYNNAME.second"; then
	echo "second action saw different uuid values"
	cat "$RSYSLOG_OUT_LOG" "$RSYSLOG_DYNNAME.second"; error_exit 1
fi
exit_test
