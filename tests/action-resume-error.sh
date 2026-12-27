#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# A resume callback returning a generic error must leave the retry loop.
# The following action must write a marker before the bounded wait ends.
. ${srcdir:=.}/diag.sh init
export RSYSLOG_TEST_RESUME_ERROR=1
generate_conf
add_conf '
module(load="./.libs/omretrytest")
:msg, contains, "msgnum:" action(type="omretrytest" action.resumeRetryCount="0")
:msg, contains, "msgnum:" action(type="omfile" file="'$RSYSLOG2_OUT_LOG'")
'
startup
injectmsg 2 1
wait_content "msgnum:00000002:" "$RSYSLOG2_OUT_LOG"
shutdown_when_empty
wait_shutdown
content_check "suspended" "$RSYSLOG_OUT_LOG"
exit_test
