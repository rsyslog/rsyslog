#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Checks that immark submits its mark messages to the ruleset it is bound to.
# immark is loaded with a one second interval and ruleset="rs"; the only
# action that writes the output file is inside ruleset "rs".
# Oracle: a "-- MARK --" line from rsyslogd shows up in the output file. The
# test waits for that line (bounded by TB_TEST_TIMEOUT) instead of sleeping
# and checks it again after shutdown.
# add 2020-12-01 by Rainer Gerhards, released under ASL 2.0
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
module(load="../plugins/immark/.libs/immark" interval="1"
	use.syslogcall="off" ruleset="rs")
ruleset(name="rs") {
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
}
'

startup
# we need just one mark message; wait for it instead of a fixed time
wait_content "rsyslogd: -- MARK --"
shutdown_when_empty
wait_shutdown
content_check "rsyslogd: -- MARK --"

exit_test
