#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Check that a stats object with very many counters is reported in JSON format
# in time that does not grow with the square of their number. The counters are
# the metrics of a dyn_stats bucket, one per injected message, so message
# content decides how many there are. impstats brackets each report with a
# BEGIN and an END message. The test passes if no report takes longer than
# MAX_REPORT_SECS from BEGIN to END and the bucket is reported with all its
# metrics. The limit is generous for slow sanitizer lanes. When each counter
# was added to the JSON object with a search for
# its name, a report of this size took several times that limit.
# This file is part of the rsyslog project, released under ASL 2.0
. ${srcdir:=.}/diag.sh init
export NUMMESSAGES=50000
MAX_REPORT_SECS=15
generate_conf
add_conf '
# stats are submitted as messages, the bucket is reported in a single one
global(maxMessageSize="2m")
# One worker only: dyn_inc() does not wait for another worker that is adding a
# metric to the bucket, it skips the metric and counts it in ops_ignored.
main_queue(queue.workerThreads="1" queue.timeoutShutdown="10000")

template(name="bracket" type="string"
	string="%timegenerated:::date-unixtimestamp%.%timegenerated:::date-subseconds% %msg%\n")
template(name="outfmt" type="string" string="%msg%\n")

ruleset(name="stats") {
	if $msg == "BEGIN" or $msg == "END" then {
		action(type="omfile" file="'${RSYSLOG_DYNNAME}'.bracket.log" template="bracket")
	} else if $msg contains "dynstats.bucket" then {
		action(type="omfile" file="'${RSYSLOG_DYNNAME}'.out.stats.log" template="outfmt")
	}
}

module(load="../plugins/impstats/.libs/impstats" interval="1" ruleset="stats" bracketing="on" format="json")

dyn_stats(name="names" resettable="off" maxCardinality="'$NUMMESSAGES'")

if $msg contains "msgnum:" then {
	set $.name = field($msg, 58, 2);
	set $.ign = dyn_inc("names", $.name);
}
'
startup
injectmsg
wait_queueempty
# all metrics exist now: the report that begins next has them, and it is
# complete when the one after it begins
wait_for_stats_flush ${RSYSLOG_DYNNAME}.bracket.log
wait_for_stats_flush ${RSYSLOG_DYNNAME}.bracket.log

# sorted by time, so that the result does not depend on the order in the file
longest=$(sort -n "${RSYSLOG_DYNNAME}.bracket.log" | awk '
	$2 == "BEGIN" { begin = $1 }
	$2 == "END" && $1 - begin > max { max = $1 - begin }
	END { printf "%d\n", max + 0.999 }')
echo "longest report took up to $longest seconds"
if [ "$longest" -gt "$MAX_REPORT_SECS" ]; then
	echo "FAIL: a report took $longest seconds, more than $MAX_REPORT_SECS"
	error_exit 1
fi

shutdown_when_empty
wait_shutdown
# Metrics are never removed here, so the largest report is the newest one.
reported=$(while IFS= read -r line; do
	tr ',{' '\n\n' <<< "$line" | grep -c '^ "[0-9]*": 1'
done < "${RSYSLOG_DYNNAME}.out.stats.log" | sort -n | tail -n 1)
if [ "$reported" -ne "$NUMMESSAGES" ]; then
	echo "FAIL: expected $NUMMESSAGES metrics in the newest report of the bucket, found $reported"
	error_exit 1
fi
exit_test
