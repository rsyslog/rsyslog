#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# A message larger than message.max.bytes is refused by the Kafka library
# before it reaches a broker. A retry cannot help. The message must go to
# errorFile and must not block the action, neither as a new message nor as a
# record from failedMsgFile.
# Setup: message.max.bytes is 2000, retries of the action are unlimited. The
# broker is unreachable, because no broker is needed for this check.
# failedMsgFile holds one large record, and one large message is injected.
# Oracle: both large messages appear in errorFile exactly once, and the main
# queue drains. An action that retries the large message would keep it, and the
# test would time out.
. ${srcdir:=.}/diag.sh init
require_plugin omkafka
# see omkafka-shutdown-reports.sh for the reason
skip_TSAN "librdkafka uses thrd_create, which the thread sanitizer does not support"
BIG=$(printf 'x%.0s' $(seq 5000))
ERRFILE="$RSYSLOG_DYNNAME.errors"
printf 'static\t\tbig-from-file%s\n' "$BIG" > "$RSYSLOG_DYNNAME.failed"
generate_conf
add_conf '
module(load="../plugins/omkafka/.libs/omkafka")
template(name="outfmt" type="string" string="%msg%\n")
local4.* action(type="omkafka" topic="static" broker="127.0.0.1:9" template="outfmt"
    resubmitOnFailure="on" keepFailedMessages="on" failedMsgFile="'$RSYSLOG_DYNNAME'.failed"
    errorFile="'$ERRFILE'" closeTimeout="500" action.resumeRetryCount="-1" action.resumeInterval="1"
    confParam=["message.max.bytes=2000"])
'
startup
injectmsg_literal "<167>Mar  1 01:00:00 host tag: big-injected$BIG"
wait_content "big-from-file" "$ERRFILE"
wait_content "big-injected" "$ERRFILE"
wait_queueempty
shutdown_immediate
wait_shutdown
for m in big-from-file big-injected; do
    [ "$(grep -c "$m" "$ERRFILE")" = 1 ] || error_exit 1 "$m not exactly once in errorFile"
done
exit_test
