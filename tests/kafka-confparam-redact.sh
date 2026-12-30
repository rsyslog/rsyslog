#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# confParam values of the Kafka modules can be secrets (sasl.password,
# ssl.key.password, ...). When librdkafka rejects one, or an entry has no
# equal sign, the error must name the parameter but never show the value,
# also when librdkafka's own reason quotes it. No broker is needed: all
# errors come from configuring librdkafka.
# Oracle: rsyslog's own messages (written to the output file) contain the
# parameter names of the three bad entries for omkafka and one for imkafka,
# "(name not shown)" for an entry whose name is malformed and would carry the
# secret (base64 padding supplies the '='), and none of the DEMO-SECRET values.
. ${srcdir:=.}/diag.sh init
require_plugin omkafka
require_plugin imkafka
generate_conf
add_conf '
module(load="../plugins/omkafka/.libs/omkafka")
module(load="../plugins/imkafka/.libs/imkafka")
input(type="imkafka" topic="t" broker="127.0.0.1:9" consumergroup="g"
      confParam=["ssl.key.passwrod=DEMO-SECRET-IN"])
syslog.* action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
local4.* action(type="omkafka" topic="t" broker="127.0.0.1:9"
    confParam=["sasl.passwrod=DEMO-SECRET-ONE"])
local4.* action(type="omkafka" topic="t" broker="127.0.0.1:9"
    confParam=["compression.codec=DEMO-SECRET-TWO"])
local4.* action(type="omkafka" topic="t" broker="127.0.0.1:9"
    topicConfParam=["sasl.password:DEMO-SECRET-THREE"])
local4.* action(type="omkafka" topic="t" broker="127.0.0.1:9"
    confParam=["sasl.password:DEMO-SECRET-FOUR=="])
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
