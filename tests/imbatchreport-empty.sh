#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Regression test for ANT-2026-TCU02XE3 (and the link part of
# ANT-2026-Y7DR96XM): a zero-length report needs no tail read and must give
# one empty record; a symbolic link matching the glob must be ignored and
# left in place. Before, the empty report led to an invalid read and the
# link's target was read as a third record.
# Oracle: after both regular reports are consumed (wait_file_lines 2), the
# sorted output is exactly "body=" and "body=normal", both are removed, and the
# link still exists. Added 2026-12 (Codex), head comment reworked in review.
. "${srcdir:=.}/diag.sh" init
generate_conf
add_conf '
module(load="../contrib/imbatchreport/.libs/imbatchreport" pollinginterval="1")
template(name="out" type="string" string="body=%msg%\n")
input(type="imbatchreport" reports="./'$RSYSLOG_DYNNAME'.*.done"
      tag="batch" delete=".done$ .rejected" ruleset="reports")
ruleset(name="reports") {
 action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="out")
}
'
: > "$RSYSLOG_DYNNAME.empty.done"
printf 'normal' > "$RSYSLOG_DYNNAME.normal.done"
ln -s "$RSYSLOG_DYNNAME.target" "$RSYSLOG_DYNNAME.link.done"
printf "ignored" > "$RSYSLOG_DYNNAME.target"
startup
wait_file_lines --abort-on-oversize "$RSYSLOG_OUT_LOG" 2
shutdown_when_empty
wait_shutdown
printf 'body=\nbody=normal\n' > "$RSYSLOG_DYNNAME.expected"
LC_ALL=C sort "$RSYSLOG_OUT_LOG" > "$RSYSLOG_DYNNAME.actual"
cmp_exact_file "$RSYSLOG_DYNNAME.expected" "$RSYSLOG_DYNNAME.actual"
[ -L "$RSYSLOG_DYNNAME.link.done" ] || error_exit 1
check_file_not_exists "$RSYSLOG_DYNNAME.empty.done"
check_file_not_exists "$RSYSLOG_DYNNAME.normal.done"
exit_test
