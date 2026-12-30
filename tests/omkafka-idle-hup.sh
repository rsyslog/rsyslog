#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# A reload before the first Kafka message must finish without a broker.
# imdiag waits for the completed HUP counter, then verifies a clean stop.
. ${srcdir:=.}/diag.sh init
require_plugin omkafka
generate_conf
add_conf '
module(load="../plugins/omkafka/.libs/omkafka")
if $msg == "unused" then action(type="omkafka" topic="unused" broker="127.0.0.1:9" reopenOnHUP="off")
'
startup
issue_HUP
shutdown_when_empty
wait_shutdown
exit_test
