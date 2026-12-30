#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# YAML companion of kafka-confparam-redact.sh: the same bad confParam entries,
# read by the YAML loader. The configuration is written out here, because a
# configuration with errors cannot be translated by the testbench.
# Oracle: as in the base test, rsyslog's own messages name the parameters of the
# bad entries, or say that the name is not shown, and none of the DEMO-SECRET
# values appears.
. ${srcdir:=.}/diag.sh init
require_yaml_support
require_plugin omkafka
require_plugin imkafka
cat > "$RSYSLOG_DYNNAME.kafka.yaml" <<'YAML'
inputs:
  - type: imkafka
    topic: t
    broker: ["127.0.0.1:9"]
    consumergroup: g
    confParam: ["ssl.key.passwrod=DEMO-SECRET-IN"]
rulesets:
  - name: kafka
    statements:
      - type: omkafka
        topic: t
        broker: ["127.0.0.1:9"]
        confParam: ["sasl.passwrod=DEMO-SECRET-ONE"]
      - type: omkafka
        topic: t
        broker: ["127.0.0.1:9"]
        confParam: ["compression.codec=DEMO-SECRET-TWO"]
      - type: omkafka
        topic: t
        broker: ["127.0.0.1:9"]
        topicConfParam: ["sasl.password:DEMO-SECRET-THREE"]
      - type: omkafka
        topic: t
        broker: ["127.0.0.1:9"]
        confParam: ["sasl.password:DEMO-SECRET-FOUR=="]
YAML
generate_conf
add_conf '
module(load="../plugins/omkafka/.libs/omkafka")
module(load="../plugins/imkafka/.libs/imkafka")
include(file="'$RSYSLOG_DYNNAME.kafka.yaml'")
syslog.* action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
local4.* call kafka
'
startup
injectmsg 0 1
shutdown_when_empty
wait_shutdown
cat "$RSYSLOG_OUT_LOG"
for name in ssl.key.passwrod sasl.passwrod compression.codec "missing equal sign" "name not shown"; do
    grep -q -- "$name" "$RSYSLOG_OUT_LOG" || error_exit 1 "no error naming '$name'"
done
if grep -q DEMO-SECRET "$RSYSLOG_OUT_LOG" "$RSYSLOG_DYNNAME.started" 2>/dev/null; then
    error_exit 1 "a confParam value was logged"
fi
exit_test
