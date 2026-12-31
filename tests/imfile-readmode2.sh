#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Check imfile ReadMode="2" (indented lines continue the previous message)
# when the file grows while it is monitored (see
# https://github.com/rsyslog/rsyslog/issues/144).
# The file starts with msgnum 0, an indented msgnum 1 and msgnum 2. After
# startup an unindented msgnum 3, an indented msgnum 4 and msgnum 5 are
# appended.
# Oracle: after shutdown the output has exactly 3 messages (0 with 1, 2,
# and 3 with 4) and contains msgnum 1 to 4. msgnum 5 must not be written:
# in ReadMode 2 a message ends only when the next unindented line arrives.
# Synchronization: an empty queue does not show that imfile has read the
# appended lines, so before shutdown the test waits for the 3 output lines
# (wait_file_lines); if they never appear, the test fails after the harness
# timeout. The 500 ms sleep after startup only makes it likely that the
# append happens while imfile already reads the file; the oracle does not
# depend on it.
# This is part of the rsyslog testbench, licensed under ASL 2.0
#export RSYSLOG_DEBUG="debug nologfuncflow noprintmutexaction stdout"
#export RSYSLOG_DEBUGLOG="log"

. ${srcdir:=.}/diag.sh init
. $srcdir/diag.sh check-inotify
generate_conf
add_conf '
global( debug.whitelist="on"
	debug.files=["imfile.c"])

module(load="../plugins/imfile/.libs/imfile")

input(type="imfile" File="./'$RSYSLOG_DYNNAME'.input" Tag="file:" ReadMode="2")
#input(type="imfile" File="./'$RSYSLOG_DYNNAME'.input.*" Tag="file:" ReadMode="2")

template(name="outfmt" type="list") {
  constant(value="HEADER ")
  property(name="msg" format="json")
  constant(value="\n")
}

if $msg contains "msgnum:" then
	action(type="omfile" file=`echo $RSYSLOG_OUT_LOG` template="outfmt")
'

# write the beginning of the file
echo 'msgnum:0
 msgnum:1' > $RSYSLOG_DYNNAME.input
echo 'msgnum:2' >> $RSYSLOG_DYNNAME.input

startup
# sleep a little to give rsyslog a chance to begin processing
rst_msleep 500

# write some more lines (see https://github.com/rsyslog/rsyslog/issues/144)
echo 'msgnum:3
 msgnum:4' >> $RSYSLOG_DYNNAME.input
echo 'msgnum:5' >> $RSYSLOG_DYNNAME.input # this one shouldn't be written to the output file because of ReadMode 2

# wait until imfile has read and rsyslog has written the three messages
wait_file_lines "$RSYSLOG_OUT_LOG" 3
shutdown_when_empty # shut down rsyslogd when done processing messages
wait_shutdown    # we need to wait until rsyslogd is finished!

## check if we have the correct number of messages
NUMLINES=$(grep -c HEADER $RSYSLOG_OUT_LOG 2>/dev/null)
if [ -z $NUMLINES ]; then
  echo "ERROR: expecting at least a match for HEADER, maybe  $RSYSLOG_OUT_LOG wasn't even written?"
  cat $RSYSLOG_OUT_LOG
  error_exit 1
else
  if [ ! $NUMLINES -eq 3 ]; then
    echo "ERROR: expecting 3 headers, got $NUMLINES"
    cat $RSYSLOG_OUT_LOG
    error_exit 1
  fi
fi

## check if all the data we expect to get in the file is there

for i in {1..4}; do
  grep msgnum:$i $RSYSLOG_OUT_LOG > /dev/null 2>&1
  if [ ! $? -eq 0 ]; then
    echo "ERROR: expecting the string 'msgnum:$i', it's not there"
    cat $RSYSLOG_OUT_LOG
    error_exit 1
  fi
done

## if we got here, all is good :)

exit_test
