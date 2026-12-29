#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Regression test: failed seek and read calls on a report must be treated as
# errors, not as byte counts (ANT-2026-TCU02XE3).
#
# Setup: the report is /proc/self/mem, a "regular file" on which
# lseek(SEEK_END) fails with EINVAL and read() at offset 0 fails with EIO.
# Before the fix the -1 results were stored in size_t variables; the copy
# loop then indexed its 512 byte stack buffer far out of bounds (ASan/UBSan
# abort, otherwise an over-read that ended in a "File too large" record).
# The file cannot be renamed, so the rejection rename fails as well and is
# only retried, which keeps the report from being read again.
#
# Oracle: rsyslogd reports that it could not manage the file and emits no
# "File too large" record for it; a sanitizer abort fails the test as well.
. ${srcdir:=.}/diag.sh init
if ! : 2>/dev/null < /proc/self/mem; then
	skip_test "needs a readable /proc/self/mem"
fi
generate_conf
add_conf '
module(load="../contrib/imbatchreport/.libs/imbatchreport" pollinginterval="1")
input(type="imbatchreport" ruleset="reports" tag="batch"
      reports="/proc/self/mem" rename="mem$ .sent .rejected")
ruleset(name="reports") {
	action(type="omfile" file="'$RSYSLOG_DYNNAME'.reports.log")
}
action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
'
startup
wait_content "could not manage the file /proc/self/mem"
shutdown_when_empty
wait_shutdown
if grep -q "File too large" "$RSYSLOG_DYNNAME.reports.log" "$RSYSLOG_OUT_LOG" 2>/dev/null; then
	echo "FAIL: unreadable report was turned into a File too large record"
	error_exit 1
fi
exit_test
