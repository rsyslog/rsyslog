#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# add 2017-04-28 by Pascal Withopf, released under ASL 2.0
#
# imfile in polling mode (1 second interval) must report a configured input
# file that does not exist exactly once, not again on every poll.
# Stimulus: rsyslogd starts while the input file is missing. The file is then
# created with three lines and, once these are delivered, removed again.
# Oracle (rsyslogd's own messages are written to RSYSLOG2_OUT_LOG):
# - the missing-file report that names this input file is awaited before the
#   file is created, so the file is provably absent when imfile first looks.
# - after shutdown that report is present, "No such file or directory"
#   occurs exactly once in the whole log, and the output holds exactly the
#   three lines.
# The two 3 second sleeps are observation windows for the negative check:
# with a 1 second polling interval each spans at least two polls of a
# missing file (before it is created, after it is removed), so a repeated
# report would be logged within them. Nothing signals "no further report",
# so these waits are fixed and short on purpose.

. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
module(load="../plugins/imfile/.libs/imfile" mode="polling" pollingInterval="1")
input(type="imfile" File="./'$RSYSLOG_DYNNAME'.input" Tag="tag1" ruleset="ruleset1")

template(name="tmpl1" type="string" string="%msg%\n")
ruleset(name="ruleset1") {
	action(type="omfile" file=`echo $RSYSLOG_OUT_LOG` template="tmpl1")
}
action(type="omfile" file=`echo $RSYSLOG2_OUT_LOG`)
'
startup
# the input file must still be missing when imfile first looks for it,
# so wait for the report about this very file before the file is created
wait_content "file.*$RSYSLOG_DYNNAME.input.*No such file or directory" "$RSYSLOG2_OUT_LOG"
# observation window: keep the file missing over some more polls
./msleep 3000

echo 'testmessage1
testmessage2
testmessage3' > $RSYSLOG_DYNNAME.input

wait_file_lines "$RSYSLOG_OUT_LOG" 3
if ! rm "./$RSYSLOG_DYNNAME.input"; then
	echo "FAIL: could not remove input file ./$RSYSLOG_DYNNAME.input"
	error_exit 1
fi
# observation window: the file is gone again, polls must not report it anew
./msleep 3000
shutdown_when_empty
wait_shutdown

grep "file.*$RSYSLOG_DYNNAME.input.*No such file or directory" ${RSYSLOG2_OUT_LOG} > /dev/null
if [ $? -ne 0 ]; then
        echo "FAIL: expected error message from missing input file not found. ${RSYSLOG2_OUT_LOG} is:"
        cat ${RSYSLOG2_OUT_LOG}
        error_exit 1
fi

if [ $(grep "No such file or directory" ${RSYSLOG2_OUT_LOG} | wc -l) -ne 1 ]; then
	echo "FAIL: expected error message is put out multiple times. ${RSYSLOG2_OUT_LOG} is:"
	cat ${RSYSLOG2_OUT_LOG}
	error_exit 1
fi

echo 'testmessage1
testmessage2
testmessage3' | cmp - $RSYSLOG_OUT_LOG
if [ ! $? -eq 0 ]; then
  echo "invalid response generated, $RSYSLOG_OUT_LOG is:"
  cat $RSYSLOG_OUT_LOG
  error_exit  1
fi;

exit_test
