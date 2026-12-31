#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Check oversizemsg.input.mode="truncate" for imfile: with
# maxMessageSize="230" a longer line read from the monitored file must be
# cut at the size limit, not dropped or split, and rsyslog must report it.
# The input file with one oversize line exists before startup.
# Oracle: after shutdown the output holds the line cut at exactly the
# expected position (grep anchored at line start and end), and rsyslog's
# "message too long ... begin of message is:" error message.
# Synchronization: an empty queue does not show that imfile has read the
# file, so before shutdown the test waits for the message and for the error
# message in the output (wait_content). If they never appear, the test
# fails after TB_TEST_TIMEOUT; that bound is hang protection only.
# add 2018-05-02 by PascalWithopf, released under ASL 2.0
. ${srcdir:=.}/diag.sh init
. $srcdir/diag.sh check-inotify
./have_relpSrvSetOversizeMode
if [ $? -eq 1 ]; then
  echo "imrelp parameter oversizeMode not available. Test stopped"
  exit 77
fi;
generate_conf
add_conf '
module(load="../plugins/imfile/.libs/imfile")
global(maxMessageSize="230"
	oversizemsg.input.mode="truncate")


input(type="imfile" File="./'$RSYSLOG_DYNNAME'.input" tag="tag:")

template(name="outfmt" type="string" string="%rawmsg%\n")
action(type="omfile" template="outfmt"
				 file=`echo $RSYSLOG_OUT_LOG`)
'
echo '<167>Mar  1 01:00:00 172.20.245.8 tag msgnum:00000000:240:XXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXX' > $RSYSLOG_DYNNAME.input
startup
# an empty queue does not show that the input has read everything
wait_content 'msgnum:00000000:240:'
wait_content 'message too long.*begin of message is:'
shutdown_when_empty # shut down rsyslogd when done processing messages
wait_shutdown

# We need the ^-sign to symbolize the beginning and the $-sign to symbolize the end
# because otherwise we won't know if it was truncated at the right length.
grep "^<167>Mar  1 01:00:00 172.20.245.8 tag msgnum:00000000:240:XXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXX$"  $RSYSLOG_OUT_LOG #> /dev/null
if [ $? -ne 0 ]; then
        echo
        echo "FAIL: expected message not found.  $RSYSLOG_OUT_LOG is:"
        cat $RSYSLOG_OUT_LOG
        error_exit 1
fi

grep "message too long.*begin of message is:"  $RSYSLOG_OUT_LOG > /dev/null
if [ $? -ne 0 ]; then
        echo
        echo "FAIL: expected error message not found.  $RSYSLOG_OUT_LOG is:"
        cat $RSYSLOG_OUT_LOG
        error_exit 1
fi


exit_test
