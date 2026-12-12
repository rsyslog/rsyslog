#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Check how format json-elasticsearch reports counters whose names become
# equal when dots are replaced by bangs. The dyn_stats metrics "a.b" (counted
# twice) and "a!b" (counted once) are both reported as "a!b". The test passes
# if the bucket is reported with that name exactly once, at the position of
# the first of the two metrics and with the value of the last one, and all
# other metrics unchanged.
# This file is part of the rsyslog project, released under ASL 2.0
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
ruleset(name="stats") {
	action(type="omfile" file="'${RSYSLOG_DYNNAME}'.out.stats.log")
}

module(load="../plugins/impstats/.libs/impstats" interval="1" ruleset="stats" bracketing="on"
	format="json-elasticsearch")

dyn_stats(name="names" resettable="off")

if $msg contains "metric:" then {
	set $.name = field($msg, 58, 2);
	set $.ign = dyn_inc("names", $.name);
}
'
startup
injectmsg_literal '<167>Mar  6 16:57:54 172.20.245.8 tag metric:a.b:
<167>Mar  6 16:57:54 172.20.245.8 tag metric:c.d:
<167>Mar  6 16:57:54 172.20.245.8 tag metric:a!b:
<167>Mar  6 16:57:54 172.20.245.8 tag metric:a.b:
<167>Mar  6 16:57:54 172.20.245.8 tag metric:e:'
wait_queueempty
wait_for_stats_flush ${RSYSLOG_DYNNAME}.out.stats.log
shutdown_when_empty
wait_shutdown
custom_content_check '{ "name": "names", "origin": "dynstats.bucket", "values": { "a!b": 1, "c!d": 1, "e": 1 } }' "${RSYSLOG_DYNNAME}.out.stats.log"
exit_test
