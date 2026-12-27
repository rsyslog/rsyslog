#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Group three messages using the minimum batch setting. The module commits
# the first, buffers the second and suspends the third once. Verify the exact
# attempt sequence after the successful commit has been recorded.
. "${srcdir:=.}/diag.sh" init
export RSYSLOG_TEST_PARTIAL=1
generate_conf
add_conf '
module(load="./.libs/omretrytest")
:msg, contains, "msgnum:" action(type="omretrytest" queue.type="LinkedList"
    queue.dequeueBatchSize="3" queue.minDequeueBatchSize="3" queue.minDequeueBatchSize.timeout="5000")
'
startup
injectmsg 1 3
wait_content "committed" "$RSYSLOG_OUT_LOG"
shutdown_when_empty
wait_shutdown
EXPECTED=$'00000001\n00000002\n00000003\n00000002\n00000003\ncommitted' cmp_exact
exit_test
