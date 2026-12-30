#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Like action-suspended-begin-no-duplicate.sh, but the batch also holds a
# message with a permanent data error, and it is the last one. The commit
# then ends in the data failure state although the first message was sent,
# and that message must not be sent a second time. The test module takes
# whole batches here. The oracle is the exact sequence of records and
# commits, and the second message in the error file.
. "${srcdir:=.}/diag.sh" init
export RSYSLOG_TEST_REFUSE_FIRST_BEGIN=1
export RSYSLOG_TEST_BATCH_IF=1
generate_conf
add_conf '
module(load="./.libs/omretrytest")
:msg, contains, "msgnum:" action(type="omretrytest" action.errorfile="'$RSYSLOG2_OUT_LOG'"
    queue.type="LinkedList" queue.dequeueBatchSize="2" queue.minDequeueBatchSize="2"
    queue.minDequeueBatchSize.timeout="1000" queue.timeoutShutdown="10000"
    action.resumeRetryCount="-1")
'
startup
injectmsg 1 2
wait_content "msgnum:00000002:" "$RSYSLOG2_OUT_LOG"
shutdown_when_empty
wait_shutdown
EXPECTED=$'00000001\ncommitted' cmp_exact
content_count_check "msgnum:00000002:" 1 "$RSYSLOG2_OUT_LOG"
exit_test
