#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Delivery reports that arrive only while omkafka closes the Kafka handle must
# still reach errorFile.
# The broker is unreachable, so the connection error opens errorFile early. The
# message stays pending: its own timeout is one minute, so its report cannot
# arrive before the shutdown. It is created when closeTimeout expires and the
# pending messages are purged.
# Oracle: errorFile holds the connection error but not the message before the
# shutdown, and holds the message after it.
# omkafka can purge pending messages only if it was built with librdkafka 1.0.1
# or later. With an older library there is no report, so the test is skipped.
. ${srcdir:=.}/diag.sh init
require_plugin omkafka
# librdkafka starts its threads with thrd_create() from the C library. The
# thread sanitizer does not support it, and any thread started this way crashes.
skip_TSAN "librdkafka uses thrd_create, which the thread sanitizer does not support"
if pkg-config --exists rdkafka 2>/dev/null && ! pkg-config --atleast-version=1.0.1 rdkafka; then
    printf 'librdkafka before 1.0.1 cannot purge pending messages, skipping test\n'
    skip_test
fi
generate_conf
add_conf '
module(load="../plugins/omkafka/.libs/omkafka")
template(name="outfmt" type="string" string="%msg%")
local4.* action(type="omkafka" topic="unreachable" broker="127.0.0.1:9"
    template="outfmt" closeTimeout="1000" errorFile="'$RSYSLOG_DYNNAME'.errors"
    confParam=["message.timeout.ms=60000"])
'
startup
injectmsg_literal "<167>Mar  1 01:00:00 host tag: pending-at-shutdown"
wait_content "logfacility" "$RSYSLOG_DYNNAME.errors"
wait_queueempty
check_not_present "pending-at-shutdown" "$RSYSLOG_DYNNAME.errors"
shutdown_immediate
wait_shutdown
content_check "pending-at-shutdown" "$RSYSLOG_DYNNAME.errors"
exit_test
