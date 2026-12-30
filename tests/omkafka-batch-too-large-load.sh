#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# With resubmitOnFailure="on" and default retry settings, omkafka must deliver
# every message even if the broker refuses all full batches and messages arrive
# much faster than they can be sent one by one. The action then has to slow
# down, and must neither drop a message nor suspend because of that.
# Setup: the topic takes 2000 bytes, the client builds batches of up to 10,000
# messages. The number of messages is several times the 10,000 waiting messages
# from which on the action slows down.
# Oracle: the topic holds each message exactly once, and errorFile was not
# created. All messages are read from the topic before the shutdown, so
# closeTimeout has no influence. A lost message makes the test time out.
. ${srcdir:=.}/diag.sh init
check_command_available kcat
export KEEP_KAFKA_RUNNING="YES"
export EXTRA_EXITCHECK=dumpkafkalogs
export EXTRA_EXIT=kafka
export NUMMESSAGES=250000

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

generate_conf
add_conf '
module(load="../plugins/omkafka/.libs/omkafka")
main_queue(queue.size="300000")
template(name="outfmt" type="string" string="%msg%")
local4.* action(type="omkafka" topic="'$RANDTOPIC'" broker="localhost:29092" template="outfmt"
    partitions.number="1" resubmitOnFailure="on" errorFile="'$RSYSLOG_DYNNAME'.errors"
    confParam=["linger.ms=100", "batch.num.messages=10000"])
'
startup
injectmsg 0 $NUMMESSAGES
kcat -b localhost:29092 -t "$RANDTOPIC" -C -o beginning -c$NUMMESSAGES -f '%s\n' > /dev/null
shutdown_when_empty
wait_shutdown
kcat -b localhost:29092 -t "$RANDTOPIC" -C -o beginning -e -f '%s\n' |
    grep -o 'msgnum:[0-9]*' | cut -d: -f2 | sort > "$RSYSLOG_OUT_LOG"
seq -f %08.0f 0 $((NUMMESSAGES - 1)) | cmp - "$RSYSLOG_OUT_LOG" || error_exit 1 "messages lost or duplicated"
[ ! -e "$RSYSLOG_DYNNAME.errors" ] || error_exit 1 "errorFile was written"
exit_test
