#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# A configuration check (rsyslogd -N1) must leave the failed message file of
# omkafka alone. Loading the file at action creation also removes it, and the
# check never writes the messages back, so they were lost for the next start.
# Oracle: the check succeeds and the file has the same content afterwards.
. ${srcdir:=.}/diag.sh init
require_plugin omkafka
file="$RSYSLOG_DYNNAME.failedmsg"
printf 'first\tk\tone\n' > "$file"
cp "$file" "$RSYSLOG_DYNNAME.expected"
generate_conf
add_conf '
module(load="../plugins/omkafka/.libs/omkafka")
local4.* action(type="omkafka" topic="unused" broker="127.0.0.1:9"
    resubmitOnFailure="on" keepFailedMessages="on" failedMsgFile="'$file'")
'
rsyslogd_config_check || error_exit 1 "configuration check failed"
cmp "$RSYSLOG_DYNNAME.expected" "$file" || error_exit 1 "the configuration check changed the failed message file"
exit_test
