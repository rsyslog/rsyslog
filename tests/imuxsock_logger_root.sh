#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Checks that imuxsock, reading the system log socket, delivers an
# ordinary message sent by logger(1) unchanged.
# Stimulus: "logger test", which logs with logger's default priority
# user.notice; the config writes only notice messages to the output file.
# Oracle: after shutdown the output file holds exactly one line and it is
# byte for byte " test" (cmp_exact), so nothing was added to or removed
# from the message text.
# Why the wait: an empty main queue does not show that the input has read
# the datagram, so the test waits, bounded by the testbench timeout, for
# the first output line. The 100 ms pause after it is only there so that
# an unexpected extra line has a chance to arrive and fail cmp_exact; it
# is not needed for the expected line.
# note: we must be root and no other syslogd running in order to
# carry out this test.
echo \[imuxsock_logger_root.sh\]: test delivery of a logger message in imuxsock
echo This test must be run as root with no other active syslogd
if [ "$EUID" -ne 0 ]; then
    exit 77 # Not root, skip this test
fi
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
$ModLoad ../plugins/imuxsock/.libs/imuxsock

$template outfmt,"%msg:%\n"
*.=notice      action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
'
startup
# send an ordinary message
logger test
# shutdown_when_empty only proves empty queues, not that the input has
# read what was just sent. Wait for the expected output; the short sleep
# stays so that unexpected extra messages can still show up.
wait_file_lines "$RSYSLOG_OUT_LOG" 1
./msleep 100
shutdown_when_empty # shut down rsyslogd when done processing messages
wait_shutdown	# we need to wait until rsyslogd is finished!
# The reference file resultdata/imuxsock_logger.log no longer exists.
export EXPECTED=" test"
cmp_exact
exit_test
