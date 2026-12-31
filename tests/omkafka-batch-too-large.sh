#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# A broker checks the size limit of a topic for the whole batch. It refuses a
# batch of small messages like a single large one, and reports the same error
# for each message in it. With resubmitOnFailure="on" omkafka must send the
# messages of such a batch again one by one.
# Setup: the topic takes 2000 bytes. linger.ms makes one batch of 200 small
# messages and one message of 5000 bytes.
# Oracle: the topic holds each small message exactly once, and errorFile holds
# only the large message, exactly once. No message is sent after the burst, so
# the repetition must not wait for new traffic. A second large message proves
# that the single refusal is final: its line follows the first one directly, so
# the first message was not sent in circles.
# The error message with the advice must appear exactly once, although two
# batches are refused: it is limited to one per minute, and the test takes far
# less than a minute between the two refusals.
# Size refusals are limited: a message is refused at most once in a batch and
# once alone. The counter failures_msg_too_large counts each message of each
# refusal. With 202 messages, of which 2 are refused alone, it can reach
# 202 + 2. A higher value means that messages were sent in circles.
. ${srcdir:=.}/diag.sh init
check_command_available kcat
export KEEP_KAFKA_RUNNING="YES"
export EXTRA_EXITCHECK=dumpkafkalogs
export EXTRA_EXIT=kafka

RANDTOPIC=$(tr -dc 'a-zA-Z0-9' < /dev/urandom | fold -w 8 | head -n 1)
download_kafka
stop_zookeeper
stop_kafka
start_zookeeper
start_kafka
create_kafka_topic $RANDTOPIC '.dep_wrk' '22181'
.dep_wrk/kafka/bin/kafka-configs.sh --bootstrap-server localhost:29092 --alter --entity-type topics \
    --entity-name "$RANDTOPIC" --add-config max.message.bytes=2000 ||
    error_exit 1 "could not set the size limit of the topic"

BIG=$(printf 'x%.0s' $(seq 5000))
ERRFILE="$RSYSLOG_DYNNAME.errors"
generate_conf
add_conf '
module(load="../plugins/impstats/.libs/impstats" interval="1" format="json" log.syslog="off"
    log.file="'$RSYSLOG_DYNNAME'.stats")
module(load="../plugins/omkafka/.libs/omkafka")
template(name="outfmt" type="string" string="%msg%")
syslog.* action(type="omfile" file="'$RSYSLOG_DYNNAME'.errlog")
local4.* action(type="omkafka" topic="'$RANDTOPIC'" broker="localhost:29092" template="outfmt"
    partitions.number="1" resubmitOnFailure="on" errorFile="'$ERRFILE'"
    confParam=["linger.ms=1000", "batch.num.messages=10000"])
'
startup
injectmsg 0 100
injectmsg_literal "<167>Mar  1 01:00:00 host tag: big1$BIG"
injectmsg 100 100
kcat -b localhost:29092 -t "$RANDTOPIC" -C -o beginning -c200 -f '%s\n' > "$RSYSLOG_DYNNAME.topic" &
KCAT=$!
wait_content "big1" "$ERRFILE"
injectmsg_literal "<167>Mar  1 01:00:00 host tag: big2$BIG"
wait_content "big2" "$ERRFILE"
# kcat ends after 200 messages; one that is missing makes the test time out
wait $KCAT
# the next statistics record contains all refusals
OMK='"name": *"omkafka"'
SEEN=$(grep -c "$OMK" "$RSYSLOG_DYNNAME.stats")
while [ "$(grep -c "$OMK" "$RSYSLOG_DYNNAME.stats")" -lt $((SEEN + 2)) ]; do
    $TESTTOOL_DIR/msleep 200 # impstats writes each second; TEST_MAX_RUNTIME is the limit
done
shutdown_when_empty
wait_shutdown
REFUSED=$(grep "$OMK" "$RSYSLOG_DYNNAME.stats" | tail -1 | sed 's/.*"failures_msg_too_large": *\([0-9]*\).*/\1/')
printf 'size refusals counted: %s\n' "$REFUSED"
[ "$REFUSED" -ge 4 ] && [ "$REFUSED" -le 204 ] || error_exit 1 "unexpected number of size refusals"
kcat -b localhost:29092 -t "$RANDTOPIC" -C -o beginning -e -f '%s\n' > "$RSYSLOG_DYNNAME.topic"
grep -o 'msgnum:[0-9]*' "$RSYSLOG_DYNNAME.topic" | cut -d: -f2 | sort > "$RSYSLOG_OUT_LOG"
seq -f %08.0f 0 199 | cmp - "$RSYSLOG_OUT_LOG" || error_exit 1 "small messages lost or duplicated"
grep -o 'big[12]' "$ERRFILE" | tr '\n' ' ' | grep -qx 'big1 big2 ' || error_exit 1 "wrong large messages in errorFile"
check_not_present "msgnum" "$ERRFILE"
[ "$(grep -c "refused a batch for topic '$RANDTOPIC'" "$RSYSLOG_DYNNAME.errlog")" = 1 ] ||
    error_exit 1 "advice not reported exactly once"
exit_test
