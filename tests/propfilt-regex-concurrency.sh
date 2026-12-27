#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Check that regex property filters give the right result from the first
# message on when several queue workers evaluate them at the same time.
# A regex that is compiled at first use reads as "no match" for the other
# workers until the compile is done. Every message that gets to the filters
# below matches all of their expressions. So none of the negated filters may
# fire and the last filter must always fire: the test fails if a message is
# written to the second output file, or if one is missing from the first.
# The first 10000 messages do not get to the filters; they only make sure
# that all workers are running when the first one does.
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
main_queue(queue.workerThreads="4" queue.workerThreadMinimumMessages="1"
	   queue.dequeueBatchSize="8")

template(name="outfmt" type="string" string="%msg:F,58:2%\n")

if $msg contains "msgnum:0001" then {
'
# Each filter statement has a compiled regex of its own, so each of them is
# one more chance to catch a worker while another one compiles. The bounded
# repetition matches nothing here; it only makes the compile take longer.
for i in $(seq 1 20); do
	add_conf '	:msg, !ereregex, "msgnum:[0-9]{8}:[a-z]{0,255}$" action(type="omfile" file="'$RSYSLOG2_OUT_LOG'" template="outfmt")
	:msg, !regex, "msgnum:[0-9][0-9]*:[a-z]*$" action(type="omfile" file="'$RSYSLOG2_OUT_LOG'" template="outfmt")
'
done
add_conf '	:msg, ereregex, "msgnum:[0-9]{8}:$" action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'
startup
injectmsg 0 20000
shutdown_when_empty
wait_shutdown
check_file_not_exists $RSYSLOG2_OUT_LOG
seq_check 10000 19999
exit_test
