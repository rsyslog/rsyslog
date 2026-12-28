#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# note: we must be root and no other syslogd running in order to
# carry out this test
echo \[imuxsock_traillf_root.sh\]: test trailing LF handling in imuxsock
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
local1.*	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
'
startup
# send a message with trailing LF
./syslog_caller -fsyslog_inject-l -m1
# shutdown_when_empty only proves empty queues, not that the input has
# read what was just sent. Wait for the expected output; the short sleep
# stays so that unexpected extra messages can still show up.
wait_file_lines "$RSYSLOG_OUT_LOG" 1
./msleep 100
shutdown_when_empty # shut down rsyslogd when done processing messages
wait_shutdown	# we need to wait until rsyslogd is finished!
# The reference file resultdata/imuxsock_traillf.log no longer exists.
export EXPECTED=" test"
cmp_exact
exit_test
