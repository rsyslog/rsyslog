#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Batches that the broker refuses as too large while omkafka closes the Kafka
# handle: the small messages must still be sent again one by one, before the
# handle is gone.
# Setup: the topic takes 2000 bytes. linger.ms is 15 seconds, so the messages
# are still waiting when the shutdown starts. The flush during the shutdown
# sends 200 small messages and one message of 5000 bytes in one batch, at the
# latest when linger.ms is over.
# Oracle: after the shutdown, the topic holds each small message exactly once
# and errorFile only the large message. closeTimeout is the limit for both
# rounds of sending; it is far larger than the time that a local broker needs.
# On a very slow machine the first round may already happen before the shutdown.
# The result must then be the same.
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
module(load="../plugins/omkafka/.libs/omkafka")
template(name="outfmt" type="string" string="%msg%")
local4.* action(type="omkafka" topic="'$RANDTOPIC'" broker="localhost:29092" template="outfmt"
    partitions.number="1" resubmitOnFailure="on" errorFile="'$ERRFILE'" closeTimeout="60000"
    confParam=["linger.ms=15000", "batch.num.messages=10000"]
    topicConfParam=["message.timeout.ms=900000"])
'
startup
injectmsg 0 100
injectmsg_literal "<167>Mar  1 01:00:00 host tag: big1$BIG"
injectmsg 100 100
shutdown_when_empty
wait_shutdown
kcat -b localhost:29092 -t "$RANDTOPIC" -C -o beginning -e -f '%s\n' > "$RSYSLOG_DYNNAME.topic"
grep -o 'msgnum:[0-9]*' "$RSYSLOG_DYNNAME.topic" | cut -d: -f2 | sort > "$RSYSLOG_OUT_LOG"
seq -f %08.0f 0 199 | cmp - "$RSYSLOG_OUT_LOG" || error_exit 1 "small messages lost or duplicated"
grep -o 'big1' "$ERRFILE" | grep -c . | grep -qx 1 || error_exit 1 "large message not exactly once in errorFile"
check_not_present "msgnum" "$ERRFILE"
exit_test
