#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Regression test for ANT-2026-SPWFO34H (link variant, found in review): a
# symbolic link planted under a report name must be ignored. Before, the
# report was found with stat(), which follows links: the target was read,
# and its owner was taken as the report owner when deciding whether an
# existing destination may be replaced.
# Scenario: "a.done" is a link to a file outside the report set,
# "b.done" is a normal report. Oracle: b is logged, the link target's
# content is not, the link is left in place and the target is unchanged.
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
module(load="../contrib/imbatchreport/.libs/imbatchreport" pollinginterval="1")
input(type="imbatchreport" ruleset="ruleset" tag="batch"
      reports="./'$RSYSLOG_DYNNAME'*.done" rename=".done$ .sent .rejected")
template(name="outfmt" type="string" string="%msg%\n")
ruleset(name="ruleset") {
   action(type="omfile" file=`echo $RSYSLOG_OUT_LOG` template="outfmt")
}
'
echo "not-a-report" > "$RSYSLOG_DYNNAME.target"
ln -s "$RSYSLOG_DYNNAME.target" "$RSYSLOG_DYNNAME.a.done" || error_exit 1
echo "report-B" > "$RSYSLOG_DYNNAME.b.done"
startup
wait_content "report-B"
# give the input some more polls to (wrongly) pick up the link
$TESTTOOL_DIR/msleep 2000
shutdown_when_empty
wait_shutdown
if grep -q "not-a-report" "$RSYSLOG_OUT_LOG"; then
	echo "FAIL: the link target was read as a report"
	error_exit 1
fi
if [ ! -L "$RSYSLOG_DYNNAME.a.done" ] || [ "$(cat "$RSYSLOG_DYNNAME.target")" != "not-a-report" ]; then
	echo "FAIL: the link or its target was changed"
	ls -l "$RSYSLOG_DYNNAME"*
	error_exit 1
fi
exit_test
