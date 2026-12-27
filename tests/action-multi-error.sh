#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# An action with two templates fails for batches of three messages. Oracle:
# in each error file record both rendered templates belong to the same
# message, and every message has a record. With a wrong step through the batch
# parameters, records from the second message of a batch on mix messages. A
# message may have more than one record, because the queue may offer a
# suspended batch again; the number of records is not part of this test.
. "${srcdir:=.}/diag.sh" init
check_command_available python3
export RSYSLOG_TEST_UNAVAILABLE=1
generate_conf
add_conf '
module(load="./.libs/omretrytest")
:msg, contains, "msgnum:" action(type="omretrytest" action.errorfile="'$RSYSLOG_OUT_LOG'"
    queue.type="LinkedList" queue.dequeueBatchSize="3" queue.minDequeueBatchSize="3" queue.minDequeueBatchSize.timeout="5000" action.resumeRetryCount="0")
'
startup
injectmsg 1 6
wait_content "msgnum:00000006:" "$RSYSLOG_OUT_LOG"
shutdown_when_empty
wait_shutdown
python3 - "$RSYSLOG_OUT_LOG" <<'PY' || error_exit 1
import json
import re
import sys
with open(sys.argv[1]) as source:
    rows = [json.loads(line) for line in source]
seen = set()
for row in rows:
    numbers = [re.search(r'msgnum:([0-9]{8}):', row[name]).group(1) for name in ('template0', 'template1')]
    assert numbers[0] == numbers[1], row
    seen.add(int(numbers[0]))
assert seen == set(range(1, 7)), rows
PY
exit_test
