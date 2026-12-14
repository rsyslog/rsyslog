#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of imkafka-json-split-valid.sh: split.json.records="on" set on
# an imkafka input through the YAML frontend. One Kafka message carries a JSON
# batch with two records. Oracle: each record arrives exactly once as its own
# message and no output line still carries the "records" wrapper. The test
# waits for both records before shutdown because the consumer joins its group
# asynchronously after startup (imkafka starts at the smallest offset).
. ${srcdir:=.}/diag.sh init
check_command_available kcat
export KEEP_KAFKA_RUNNING="YES"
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
include(file="'${RSYSLOG_DYNNAME}'.yaml")
'
cat > "${RSYSLOG_DYNNAME}.yaml" <<YAMLEOF
modules:
  - load: "../plugins/imkafka/.libs/imkafka"

inputs:
  - type: imkafka
    topic: "${RANDTOPIC}"
    broker: "127.0.0.1:29092"
    consumergroup: "default"
    split.json.records: "on"
    ruleset: main
    confParam:
      - "compression.codec=none"
      - "session.timeout.ms=10000"
      - "socket.timeout.ms=5000"
      - "socket.keepalive.enable=true"
      - "reconnect.backoff.jitter.ms=1000"
      - "enable.partition.eof=false"

rulesets:
  - name: main
    actions:
      - type: omfile
        file: "${RSYSLOG_OUT_LOG}"
YAMLEOF
startup

printf '%s\n' '{"records":[{"time":"2025-02-20T03:19:34.655Z","msg":"msgnum:00000001:"},{"time":"2025-02-20T03:19:34.693Z","msg":"msgnum:00000002:"}]}' | kcat -P -b localhost:29092 -t $RANDTOPIC

content_check_with_count 'msgnum:00000001:' 1 $TB_TEST_TIMEOUT
content_check_with_count 'msgnum:00000002:' 1 $TB_TEST_TIMEOUT

shutdown_when_empty
wait_shutdown

delete_kafka_topic $RANDTOPIC '.dep_wrk' '22181'

content_count_check "msgnum:00000001:" 1
content_count_check "msgnum:00000002:" 1
check_not_present '^[^"]*"records":'

exit_test
