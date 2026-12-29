#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# added 2026-12-13 by Rainer Gerhards, released under ASL 2.0
#
# Intent: a configured programkey or timestampkey that appears in the
# trailing structured data WITHOUT its separator ('="' resp. '=') must be
# ignored. Before the fix, imbatchreport skipped the separator unchecked; for a
# key at the very end of a report (no line feed after ']') that skip stepped
# over the NUL terminator of the 150-byte tail buffer. For reports of 150 bytes
# or more the following strchr()/digit scan read past the stack buffer (ASan
# stack-buffer-overflow, ANT-2026-T5W8APEA); shorter reports took stale bytes
# of an earlier report as APP-NAME.
#
# Setup: two reports of 155 resp. 157 bytes, both without a trailing line feed.
# a: ends in a bare programkey "[KSH]".
# b: ends in "[y END]" with timestampkey="END]" (a key ending in ']', the
#    only way the timestamp skip can pass the NUL).
# Oracle: both reports are consumed (any order, output sorted) and logged with the fallback tag "batch"
# as APP-NAME and the file mtime as timestamp (cmp_exact). On an unfixed build
# ASan aborts rsyslogd while reading report a (or b), so the output does not
# match and the test fails.
. ${srcdir:=.}/diag.sh init
export NUMMESSAGES=2
export QUEUE_EMPTY_CHECK_FUNC=wait_file_lines
generate_conf
add_conf '
global(maxmessagesize="820")
module(load="../contrib/imbatchreport/.libs/imbatchreport" pollinginterval="1")
global(localhostname="server")
input(type="imbatchreport" ruleset="ruleset" tag="batch"
      severity="info" facility="local0"
      reports="./'$RSYSLOG_DYNNAME'*.done"
      programkey="KSH" timestampkey="END]"
      delete=".done$ 	.rejected"
      )
ruleset(name="ruleset") {
   action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="RSYSLOG_SyslogProtocol23Format")
}
'
x150=$(printf 'x%.0s' $(seq 1 150))
y150=$(printf 'y%.0s' $(seq 1 150))
printf '%s[KSH]' "$x150" > $RSYSLOG_DYNNAME.a.done
printf '%s[y END]' "$y150" > $RSYSLOG_DYNNAME.b.done
touch -d @1552143924 $RSYSLOG_DYNNAME.a.done $RSYSLOG_DYNNAME.b.done
startup
shutdown_when_empty
wait_shutdown
# the two reports may be picked up in either order
sort -o $RSYSLOG_OUT_LOG $RSYSLOG_OUT_LOG
export EXPECTED="<134>1 2019-03-09T15:05:24.000000+00:00 server batch - - [KSH] $x150
<134>1 2019-03-09T15:05:24.000000+00:00 server batch - - [y END] $y150"
cmp_exact
if [ -e $RSYSLOG_DYNNAME.a.done ] || [ -e $RSYSLOG_DYNNAME.b.done ]; then
  echo "a batch report was not consumed"
  ls $RSYSLOG_DYNNAME*
  error_exit 1
fi
exit_test
