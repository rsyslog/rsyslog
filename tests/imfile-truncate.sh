#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Check that imfile with reopenOnTruncate="on" keeps reading a file that is
# truncated and rewritten while it is monitored (see
# https://github.com/rsyslog/rsyslog/issues/1090).
# The file starts with msgnum 0 and 1. It is then replaced in place by the
# shorter content msgnum 2, and after that msgnum 3 and 4 are appended.
# Oracle: after shutdown the output holds exactly the sequence 0..4.
# Synchronization: each step destroys or changes what imfile still has to
# read, and an empty queue only shows that what was read so far has been
# processed. So the test waits for 2 output lines before it truncates, for
# 3 before it appends, and for 5 before it shuts down. Otherwise a slow
# reader could miss msgnum 0 and 1, or never see the shorter file. A step
# that never shows up fails the test after the harness timeout; these
# bounds are hang protection only.
# addd 2016-10-06 by RGerhards, released under ASL 2.0
. ${srcdir:=.}/diag.sh init
. $srcdir/diag.sh check-inotify
generate_conf
add_conf '
module(load="../plugins/imfile/.libs/imfile")

input(type="imfile" File="./'$RSYSLOG_DYNNAME'.input" Tag="file:" reopenOnTruncate="on")

template(name="outfmt" type="string" string="%msg:F,58:2%\n")
if $msg contains "msgnum:" then {
	action( type="omfile" file=`echo $RSYSLOG_OUT_LOG` template="outfmt")
} else {
	action( type="omfile" file="'$RSYSLOG_DYNNAME'.rsyslog")
}
'

# write the beginning of the file
echo 'msgnum:0
msgnum:1' > $RSYSLOG_DYNNAME.input

startup

# the initial content must be in the output before it is destroyed
wait_file_lines "$RSYSLOG_OUT_LOG" 2

# truncate and write some more lines (see https://github.com/rsyslog/rsyslog/issues/1090)
echo 'msgnum:2' > $RSYSLOG_DYNNAME.input
# imfile must have seen the shorter file before it grows again
wait_file_lines "$RSYSLOG_OUT_LOG" 3

echo 'msgnum:3
msgnum:4' >> $RSYSLOG_DYNNAME.input

# an empty queue does not show that the input has read everything
wait_file_lines "$RSYSLOG_OUT_LOG" 5
shutdown_when_empty # shut down rsyslogd when done processing messages
wait_shutdown

printf 'Messages from rsyslog itself:\n'
cat -n $RSYSLOG_DYNNAME.rsyslog

seq_check 0 4
exit_test
