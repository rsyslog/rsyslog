#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Regression test for finishing reports in a shared report directory
# (ANT-2026-J10E4UU8, ANT-2026-SPWFO34H, ANT-2026-ZJEVO0E3).
#
# Setup: rename="$ .sent .bad" is a zero-width match at the end of the name,
# so the whole suffix is appended to the existing name (the destination
# buffer must hold the full name plus suffix and terminator).
# - a.done: its destination a.done.sent is a directory, so the rename must
#   fail. The report is delivered once, the input keeps running and later
#   reports (b.done) are still collected; a.done stays in place.
# - c.done: its destination is a regular file of the same owner. It is
#   replaced as before, so producers that reuse report names keep working.
# - d.done (only when run as root): its destination belongs to another
#   account and must keep its contents; d.done stays in place.
#
# Oracle: the exact output (each report once, in order), the file contents
# and names checked below. Before the fixes ASan reported a heap overflow
# when building the destination name, a failed rename stopped the input
# (b.done never arrived), and a destination of another account was replaced.
. "${srcdir:=.}/diag.sh" init
generate_conf
add_conf '
module(load="../contrib/imbatchreport/.libs/imbatchreport" pollinginterval="1")
template(name="out" type="string" string="%msg%\n")
input(type="imbatchreport" reports="./'$RSYSLOG_DYNNAME'.*.done"
      tag="batch" rename="$ .sent .bad" ruleset="reports")
ruleset(name="reports") {
 action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="out")
}
'
as_root=0
if [ "$(id -u)" -eq 0 ] && id nobody >/dev/null 2>&1; then
	as_root=1
fi
mkdir "$RSYSLOG_DYNNAME.a.done.sent"
printf old > "$RSYSLOG_DYNNAME.c.done.sent"
if [ $as_root -eq 1 ]; then
	printf other > "$RSYSLOG_DYNNAME.d.done.sent"
	chown nobody "$RSYSLOG_DYNNAME.d.done.sent"
fi
printf first > "$RSYSLOG_DYNNAME.a.done"
startup
wait_content first
printf later > "$RSYSLOG_DYNNAME.b.done"
wait_content later
printf reused > "$RSYSLOG_DYNNAME.c.done"
wait_content reused
expected="first
later
reused"
if [ $as_root -eq 1 ]; then
	printf foreign > "$RSYSLOG_DYNNAME.d.done"
	wait_content foreign
	expected="$expected
foreign"
fi
shutdown_when_empty
wait_shutdown
[ -d "$RSYSLOG_DYNNAME.a.done.sent" ] || error_exit 1
[ "$(cat "$RSYSLOG_DYNNAME.a.done")" = first ] || error_exit 1
[ "$(cat "$RSYSLOG_DYNNAME.b.done.sent")" = later ] || error_exit 1
[ "$(cat "$RSYSLOG_DYNNAME.c.done.sent")" = reused ] || error_exit 1
[ ! -e "$RSYSLOG_DYNNAME.c.done" ] || error_exit 1
if [ $as_root -eq 1 ]; then
	[ "$(cat "$RSYSLOG_DYNNAME.d.done.sent")" = other ] || error_exit 1
	[ "$(cat "$RSYSLOG_DYNNAME.d.done")" = foreign ] || error_exit 1
else
	echo "note: not root, cross-owner destination check skipped"
fi
export EXPECTED="$expected"
cmp_exact
exit_test
