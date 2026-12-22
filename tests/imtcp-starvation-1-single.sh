#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Same as imtcp-starvation-1.sh, but with a single imtcp worker thread.
# With one worker, the read cap (starvationProtection.maxReads="1") must
# rearm the descriptor instead of handing it to a worker pool. Oracle:
# seq_check over all 10000 messages proves that no record was stranded by
# the rearm after each one-read turn.
. ${srcdir:=.}/diag.sh init
export NUMMESSAGES=10000
export QUEUE_EMPTY_CHECK_FUNC=wait_file_lines
generate_conf
add_conf '
module(load="../plugins/imtcp/.libs/imtcp")
input(type="imtcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port" workerThreads="1" starvationProtection.maxReads="1")

template(name="outfmt" type="string" string="%msg:F,58:2%\n")
:msg, contains, "msgnum:" action(type="omfile" template="outfmt"
			         file="'$RSYSLOG_OUT_LOG'")
'
startup
tcpflood -m $NUMMESSAGES
shutdown_when_empty
wait_shutdown
seq_check
exit_test
