#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# very basic check for immark module - nevertheless, there is not
# much more to test for...
# add 2020-12-01 by Rainer Gerhards, released under ASL 2.0
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
module(load="../plugins/immark/.libs/immark" interval="1"
	use.syslogcall="off" ruleset="rs" markmessagetext="My MARK Message")
ruleset(name="rs") {
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
}
'

startup
# we need just one mark message; wait for it instead of a fixed time
wait_content "rsyslogd: My MARK Message"
shutdown_when_empty
wait_shutdown
content_check "rsyslogd: My MARK Message"

exit_test
