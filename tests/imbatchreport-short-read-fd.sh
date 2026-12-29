#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Regression test: a report whose tail read comes back short must not leak
# the report descriptor (ANT-2026-2VEVTEAC).
#
# Setup: /sys/kernel/uevent_seqnum reports st_size 4096 but returns only a
# few bytes, so the structured-data tail read in readAndSendFile() is short
# and the function takes its read-error exit. The file lives on read-only
# sysfs, so the following rename to the reject name fails as well, which
# keeps the report from being opened a second time.
#
# Oracle: after rsyslogd has logged the read error and the rename failure,
# no descriptor of rsyslogd may still refer to the sysfs file. Before the
# fix the early return skipped close() and one descriptor stayed open.
. ${srcdir:=.}/diag.sh init
src=/sys/kernel/uevent_seqnum
if [ ! -r "$src" ] || [ "$(stat -c %s "$src" 2>/dev/null)" != 4096 ] || [ ! -d /proc/self/fd ]; then
	skip_test "needs readable $src with st_size 4096 and /proc/<pid>/fd"
fi
generate_conf
add_conf '
module(load="../contrib/imbatchreport/.libs/imbatchreport" pollinginterval="1")
input(type="imbatchreport" ruleset="reports" tag="batch"
      reports="'$src'" rename="seqnum$ .sent .rejected")
ruleset(name="reports") {
	action(type="omfile" file="'$RSYSLOG_DYNNAME'.reports.log")
}
action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
'
startup
wait_content "structured data failed"
# the rename attempt follows the read error; wait for its diagnostic
for i in $(seq 1 100); do
	grep -q -E "deferring rename|module stopped" "$RSYSLOG_OUT_LOG" && break
	$TESTTOOL_DIR/msleep 100
done
grep -q -E "deferring rename|module stopped" "$RSYSLOG_OUT_LOG" || error_exit 1
leaked=0
for fd in /proc/$(getpid)/fd/*; do
	[ "$(readlink "$fd")" = "$src" ] && leaked=$((leaked + 1))
done
shutdown_when_empty
wait_shutdown
if [ "$leaked" -ne 0 ]; then
	echo "FAIL: rsyslogd still holds $leaked descriptor(s) on $src"
	error_exit 1
fi
exit_test
