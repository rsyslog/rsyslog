#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# A kernel log line longer than maxMessageSize is submitted in parts.
# The continuation part has no kernel prefix: text at its start that
# looks like a PRI ("<0>") must stay message text and must not set the
# severity. The following complete lines must be PRI-parsed again.
# Oracle: exact facility.severity and first 12 text bytes per message.
# The first line is exactly maxMessageSize (1024) bytes long without LF,
# so the first read() from the LogPath file ends at the split point.
. ${srcdir:=.}/diag.sh init
{
	printf '<6>msgnum:1 '
	head -c 1012 /dev/zero | tr '\0' 'x'
	printf '<0>msgnum:2\n<6>msgnum:3\n<30>msgnum:4\n'
} > "$RSYSLOG_DYNNAME.kmsg"
generate_conf
add_conf '
global(maxMessageSize="1024")
module(load="../plugins/imklog/.libs/imklog" logpath="'$RSYSLOG_DYNNAME'.kmsg"
       permitnonkernelfacility="on")

template(name="outfmt" type="string"
	 string="%syslogfacility-text%.%syslogseverity-text% %msg:1:12%\n")
if $syslogtag == "kernel:" then
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
'
startup
wait_file_lines "$RSYSLOG_OUT_LOG" 4
shutdown_when_empty
wait_shutdown
export EXPECTED='kern.info msgnum:1 xxx
kern.info <0>msgnum:2
kern.info msgnum:3
daemon.info msgnum:4'
cmp_exact
exit_test
