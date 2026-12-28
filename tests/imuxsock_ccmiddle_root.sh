#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Checks that imuxsock, reading the system log socket, escapes a control
# character in the middle of a message.
# Stimulus: syslog_caller -fsyslog_inject-c sends one local1 message with
# the text "test 1<TAB>2" through liblogging-stdlog.
# Oracle: after shutdown the output file holds exactly one line and it is
# byte for byte " test 1#0112" (cmp_exact), i.e. the tab was replaced by
# its #011 escape and nothing else was added, dropped or changed.
# Why the wait: an empty main queue does not show that the input has read
# the datagram, so the test waits, bounded by the testbench timeout, for
# the first output line. The 100 ms pause after it is only there so that
# an unexpected extra line has a chance to arrive and fail cmp_exact; it
# is not needed for the expected line.
# note: we must be root and no other syslogd running in order to
# carry out this test
echo \[imuxsock_ccmiddle_root.sh\]: test control character in the middle of a message in imuxsock
echo This test must be run as root with no other active syslogd
if [ "$EUID" -ne 0 ]; then
    exit 77 # Not root, skip this test
fi
./syslog_caller -fsyslog_inject-l -m0 > /dev/null 2>&1
no_liblogging_stdlog=$?
if [ $no_liblogging_stdlog -ne 0 ];then
  echo "liblogging-stdlog not available - skipping test"
  exit 77
fi
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
$ModLoad ../plugins/imuxsock/.libs/imuxsock

$template outfmt,"%msg:%\n"
local1.*    action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
'
startup
# send a message with an embedded tab
./syslog_caller -fsyslog_inject-c -m1
# shutdown_when_empty only proves empty queues, not that the input has
# read what was just sent. Wait for the expected output; the short sleep
# stays so that unexpected extra messages can still show up.
wait_file_lines "$RSYSLOG_OUT_LOG" 1
./msleep 100
shutdown_when_empty # shut down rsyslogd when done processing messages
wait_shutdown	# we need to wait until rsyslogd is finished!
export EXPECTED=" test 1#0112"
cmp_exact
exit_test
