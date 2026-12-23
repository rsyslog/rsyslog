#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Kernel log text can contain control characters chosen by unprivileged
# processes (for example in the task name). imklog must apply the same
# control character escaping as the message parser does for other
# inputs (parser.escapeControlCharactersOnReceive, on by default).
# Oracle: ESC, CR and BEL appear as #ooo escapes in %msg%, also after
# the kernel timestamp was stripped. Input comes from a regular file via
# LogPath, so the test does not need root.
. ${srcdir:=.}/diag.sh init
printf '<6>msgnum:1 \033[31mRED\r\aEND\n<6>[   12.345678] \033[2Jmsgnum:2\n' > "$RSYSLOG_DYNNAME.kmsg"
generate_conf
add_conf '
module(load="../plugins/imklog/.libs/imklog" logpath="'$RSYSLOG_DYNNAME'.kmsg")

template(name="outfmt" type="string"
	 string="%syslogfacility-text%.%syslogseverity-text% %msg%\n")
if $syslogtag == "kernel:" then
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
'
startup
wait_file_lines "$RSYSLOG_OUT_LOG" 2
shutdown_when_empty
wait_shutdown
export EXPECTED='kern.info msgnum:1 #033[31mRED#015#007END
kern.info  #033[2Jmsgnum:2'
cmp_exact
exit_test
