#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Regression test for ANT-2026-O62A5BON (and the review follow-up on control
# characters): a report that is too large for maxMessageSize is replaced by
# the notice "File too large : <path>". The path is chosen by the producer.
# With a small maxMessageSize (128) and a 200+ byte name, the notice used to
# overflow the message buffer (heap overflow, caught by ASan). Control
# characters in the name (here ESC and LF) must be escaped as "#ooo" both in
# the notice and in $!metadata!filename, so the name cannot start a new line
# or carry terminal escapes.
# Oracle: rsyslogd shuts down normally (no sanitizer abort), the report is
# renamed to .rejected, and the output is exactly one line: the notice, cut at
# 128 bytes, and the complete metadata filename, both with "#033" and "#012".
. ${srcdir:=.}/diag.sh init
name="$RSYSLOG_DYNNAME"$'.x\033[1mbold\nnext'"$(printf 'N%.0s' {1..180})"
generate_conf
add_conf '
global(maxmessagesize="128")
module(load="../contrib/imbatchreport/.libs/imbatchreport" pollinginterval="1")
input(type="imbatchreport" ruleset="ruleset" tag="batch"
      reports="./'$RSYSLOG_DYNNAME'*.done" rename=".done$ .sent .rejected")
template(name="outfmt" type="string" string="%msg%|%$!metadata!filename%\n")
ruleset(name="ruleset") {
   action(type="omfile" file=`echo $RSYSLOG_OUT_LOG` template="outfmt")
}
'
printf 'line %s\n' $(seq 1 100) > "$name.done"
startup
for i in $(seq 1 100); do
	[ -e "$name.rejected" ] && break
	$TESTTOOL_DIR/msleep 100
done
shutdown_when_empty
wait_shutdown
if [ ! -e "$name.rejected" ]; then
	echo "FAIL: the report was not renamed to .rejected"
	ls -b "$RSYSLOG_DYNNAME"*
	error_exit 1
fi
shown="$RSYSLOG_DYNNAME.x#033[1mbold#012next$(printf 'N%.0s' {1..180}).done"
notice="File too large : ./$shown"
export EXPECTED="${notice:0:128}|$shown"
cmp_exact
exit_test
