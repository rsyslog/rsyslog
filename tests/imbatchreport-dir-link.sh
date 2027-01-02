#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Regression test: a report directory that another account replaced by a
# symbolic link must not be followed (ANT-2026-Y7DR96XM, directory variant).
#
# Setup (needs root, because the link must belong to another account than
# the one rsyslogd runs as):
# - $DYN.reports is a link owned by "nobody" to $DYN.victim, which holds
#   victim.done. This is what a producer that owns the parent of its report
#   directory can do: swap the directory for a link to a foreign directory.
# - $DYN.trusted is a link owned by root to $DYN.real. Links of root (or of
#   rsyslogd's own user) are still followed, like /var/run -> /run.
# Both inputs are polled by the same thread, one after the other. Two
# control reports in $DYN.real, the second written after the first was
# collected, prove that the link input was polled at least once.
#
# Oracle: both control reports arrive through the trusted link, the victim
# file keeps its name, its contents are not logged, and an error names the
# refused directory. Before the fix the victim file was logged and deleted.
. ${srcdir:=.}/diag.sh init
if [ "$(id -u)" -ne 0 ] || ! id nobody >/dev/null 2>&1; then
	skip_test "needs root and a 'nobody' account to create a foreign link"
fi
mkdir "$RSYSLOG_DYNNAME.victim" "$RSYSLOG_DYNNAME.real"
printf 'victim data' > "$RSYSLOG_DYNNAME.victim/victim.done"
ln -s "$RSYSLOG_DYNNAME.victim" "$RSYSLOG_DYNNAME.reports"
# not "chown -h": some versions leave the owner of a link to a directory
# unchanged, and the link would then be one that rsyslogd trusts
$PYTHON -c 'import os, sys; os.lchown(sys.argv[1], int(sys.argv[2]), -1)' \
	"$RSYSLOG_DYNNAME.reports" "$(id -u nobody)"
if [ "$(stat -c %u "$RSYSLOG_DYNNAME.reports")" != "$(id -u nobody)" ]; then
	skip_test "cannot give a symbolic link to another account"
fi
ln -s "$RSYSLOG_DYNNAME.real" "$RSYSLOG_DYNNAME.trusted"
generate_conf
add_conf '
module(load="../contrib/imbatchreport/.libs/imbatchreport" pollinginterval="1")
template(name="out" type="string" string="%msg%\n")
input(type="imbatchreport" reports="./'$RSYSLOG_DYNNAME'.reports/*.done"
      tag="batch" delete=".done$ .rejected" ruleset="reports")
input(type="imbatchreport" reports="./'$RSYSLOG_DYNNAME'.trusted/*.done"
      tag="batch" delete=".done$ .rejected" ruleset="reports")
ruleset(name="reports") {
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="out")
}
action(type="omfile" file="'$RSYSLOG_DYNNAME'.errors.log")
'
startup
printf 'control one' > "$RSYSLOG_DYNNAME.real/c1.done"
wait_content "control one"
printf 'control two' > "$RSYSLOG_DYNNAME.real/c2.done"
wait_content "control two"
shutdown_when_empty
wait_shutdown
[ -e "$RSYSLOG_DYNNAME.victim/victim.done" ] || { echo "FAIL: victim file removed"; error_exit 1; }
if grep -q "victim data" "$RSYSLOG_OUT_LOG"; then
	echo "FAIL: contents of the foreign directory were logged"
	error_exit 1
fi
content_check "cannot open report directory" "$RSYSLOG_DYNNAME.errors.log"
export EXPECTED='control one
control two'
cmp_exact
exit_test
