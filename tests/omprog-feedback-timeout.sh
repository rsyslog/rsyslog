#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This file is part of the rsyslog project, released under ASL 2.0

# This test tests the feedback feature of omprog (confirmMessages=on),
# by checking that omprog restarts the program if it does not send the
# feedback before the configured 'confirmTimeout'. Also tests the
# keep-alive feature.
#
# The program does not confirm message 4 in time, is restarted, and gets that
# message again. It needs longer than confirmTimeout for message 7, but sends
# dots meanwhile, which must keep it alive. The exact sequence of messages in
# the output of the program is the oracle.
# confirmTimeout must be longer than a busy machine may stall: if the program
# is late a second time, rsyslog sends all messages of the batch again, which
# is correct, but not the expected sequence. The times in the program
# (11.5 and 8 x 1.5 seconds) must stay above confirmTimeout.

. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
module(load="../plugins/omprog/.libs/omprog")

template(name="outfmt" type="string" string="%msg%\n")

:msg, contains, "msgnum:" {
    action(
        type="omprog"
        binary=`echo $srcdir/testsuites/omprog-feedback-timeout-bin.sh`
        template="outfmt"
        name="omprog_action"
        queue.type="Direct"  # the default; facilitates sync with the child process
        confirmMessages="on"
        confirmTimeout="10000"  # 10 seconds
        action.resumeInterval="1"
        action.resumeRetryCount="10"
        reportFailures="on"
    )
}
'
startup
injectmsg 0 10
content_check_with_count "=> msgnum:00000004:" 2 90
shutdown_when_empty
wait_shutdown

export EXPECTED="Starting
<= OK
=> msgnum:00000000:
<= OK
=> msgnum:00000001:
<= OK
=> msgnum:00000002:
<= OK
=> msgnum:00000003:
<= OK
=> msgnum:00000004:
<= (timeout)
Starting
<= OK
=> msgnum:00000004:
<= OK
=> msgnum:00000005:
<= OK
=> msgnum:00000006:
<= OK
=> msgnum:00000007:
<= ........OK
=> msgnum:00000008:
<= OK
=> msgnum:00000009:
<= OK"

cmp_exact $RSYSLOG_OUT_LOG

exit_test
