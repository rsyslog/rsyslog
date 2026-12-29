#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Regression test for the delete-mode variant of ANT-2026-ZJEVO0E3: a report
# whose removal fails must not stop the input for all other reports.
# Before, a failed unlink() set the instance-wide must_stop ("module stopped
# : unable to delete"), so one producer could stop collection for everybody
# (for example by swapping its report with a directory before the unlink).
# The test makes unlink() fail deterministically: the report directory is a
# read-only bind mount (EROFS) in a private mount namespace (needs root;
# skipped otherwise). After report A has been read, the mount is made
# writable again and report B is dropped.
# Oracle: A is logged exactly once (not re-read while its removal is
# retried), B is logged (the input still runs), and A is removed by the
# retry once the directory is writable.
if [ "$IMBATCHREPORT_DELETE_FAILURE_MNTNS" != "yes" ]; then
	if ! unshare --mount --propagation private true > /dev/null 2>&1; then
		echo "SKIP: cannot create a private mount namespace (needs root)"
		exit 77
	fi
	export IMBATCHREPORT_DELETE_FAILURE_MNTNS=yes
	exec unshare --mount --propagation private "${BASH:-bash}" "$0" "$@"
fi
. ${srcdir:=.}/diag.sh init
REPORTS="$RSYSLOG_DYNNAME.reports"
mkdir "$REPORTS" || error_exit 1
generate_conf
add_conf '
module(load="../contrib/imbatchreport/.libs/imbatchreport" pollinginterval="1")
input(type="imbatchreport" ruleset="ruleset" tag="batch"
      reports="./'$REPORTS'/*.done" delete=".done$ .rejected")
template(name="outfmt" type="string" string="%msg%\n")
ruleset(name="ruleset") {
   action(type="omfile" file=`echo $RSYSLOG_OUT_LOG` template="outfmt")
}
'
echo "report-A" > "$REPORTS/a.done"
mount --bind "$REPORTS" "$REPORTS" && mount -o remount,bind,ro "$REPORTS" || {
	echo "SKIP: cannot create a read-only bind mount"
	exit 77
}
startup
wait_content "report-A"
# let some polls retry the removal while the directory is read-only
$TESTTOOL_DIR/msleep 3000
mount -o remount,bind,rw "$REPORTS" || error_exit 1
echo "report-B" > "$REPORTS/b.done"
wait_content "report-B"
for i in $(seq 1 50); do
	[ -e "$REPORTS/a.done" ] || break
	$TESTTOOL_DIR/msleep 100
done
shutdown_when_empty
wait_shutdown
umount "$REPORTS"
content_count_check "report-A" 1
if [ -e "$REPORTS/a.done" ]; then
	echo "FAIL: report A was not removed after the directory became writable"
	error_exit 1
fi
exit_test
