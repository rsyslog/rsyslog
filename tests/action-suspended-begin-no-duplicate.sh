#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# A message whose transaction cannot be started right away is kept in the
# transaction and sent by the retry. It must not also stay on the action
# queue and be sent a second time. The test module refuses the first
# transaction only. The second message is injected after the first commit,
# so it is queued behind a copy of the first one, if there is such a copy.
# The oracle is the exact sequence of records and commits.
. "${srcdir:=.}/diag.sh" init
export RSYSLOG_TEST_REFUSE_FIRST_BEGIN=1
generate_conf
add_conf '
module(load="./.libs/omretrytest")
:msg, contains, "msgnum:" action(type="omretrytest" queue.type="LinkedList"
    queue.dequeueBatchSize="1" action.resumeRetryCount="-1")
'
startup
injectmsg 1 1
wait_content "committed" "$RSYSLOG_OUT_LOG"
injectmsg 2 1
wait_content "00000002" "$RSYSLOG_OUT_LOG"
shutdown_when_empty
wait_shutdown
EXPECTED=$'00000001\ncommitted\n00000002\ncommitted' cmp_exact
exit_test
