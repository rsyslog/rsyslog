#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Test for imkafka JSON message splitting with non-array records field
# This file is part of the rsyslog project, released under ASL 2.0
#
# Oracle: kcat publishes the batch right after rsyslog startup. imkafka may
# not have joined its consumer group yet; auto.offset.reset=smallest still
# delivers the record once it has, but a bare shutdown_when_empty would see an
# empty main queue and stop rsyslog first. So the test waits (wait_content,
# bounded by TB_TEST_TIMEOUT) for the expected output before shutting down.
. ${srcdir:=.}/diag.sh init
check_command_available kcat
export KEEP_KAFKA_RUNNING="YES"

export TESTMESSAGES=1
export TESTMESSAGESFULL=$TESTMESSAGES
# Set EXTRA_EXITCHECK to dump kafka/zookeeperlogfiles on failure only.
export EXTRA_EXITCHECK=dumpkafkalogs
export EXTRA_EXIT=kafka

RANDTOPIC="$(printf '%08x' "$(( (RANDOM<<16) ^ RANDOM ))")"
export RANDTOPIC

download_kafka
stop_zookeeper
stop_kafka

start_zookeeper
start_kafka
wait_for_kafka_startup
create_kafka_topic $RANDTOPIC '.dep_wrk' '22181'

generate_conf
add_conf '
main_queue(queue.timeoutactioncompletion="60000" queue.timeoutshutdown="60000")

module(load="../plugins/imkafka/.libs/imkafka")
/* Polls messages from kafka server with JSON splitting enabled */
input(	type="imkafka"
	topic="'$RANDTOPIC'"
	broker="127.0.0.1:29092"
	consumergroup="default"
	split.json.records="on"
	confParam=[ "compression.codec=none",
		"session.timeout.ms=10000",
		"socket.timeout.ms=5000",
		"socket.keepalive.enable=true",
		"reconnect.backoff.jitter.ms=1000",
		"enable.partition.eof=false" ]
	)

action( type="omfile" file=`echo $RSYSLOG_OUT_LOG`)
'
startup

# Inject a JSON message where "records" is an object, not an array
printf '%s\n' '{"records":{"time":"2025-02-20T03:19:34.655Z","msg":"test"}}' | kcat -P -b localhost:29092 -t $RANDTOPIC

# wait until imkafka delivered the record(s), see oracle note above
wait_content "splitJsonRecords: 'records' is not an array, forwarding as-is"
shutdown_when_empty
wait_shutdown

delete_kafka_topic $RANDTOPIC '.dep_wrk' '22181'

# Check that warning was logged about records not being an array
content_check "splitJsonRecords: 'records' is not an array, forwarding as-is"

# Check that the message was forwarded as-is (not split)
content_check '{"records":{"time":"2025-02-20T03:19:34.655Z","msg":"test"}}'

exit_test
