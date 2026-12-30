#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# This is part of the rsyslog testbench, licensed under ASL 2.0
# Check that the Prometheus stats renderer does not use counters that are
# destructed while it walks a stats object. percentile_observe() links the pNN
# counters of a new stat name into the bucket's stats object and destructs
# them again when the name is too long for the window_* counters. The stat
# name is $hostname here, so each message with the 120-byte hostname does
# that while impstats renders once per second.
# Pass: rsyslogd does not abort (a renderer that touches a destructed counter
# is caught by ASan or valgrind, or segfaults), no message is lost, and the
# counters of a stat name that fits are present in the Prometheus output.
. ${srcdir:=.}/diag.sh init
export STATSFILE="${RSYSLOG_DYNNAME}.out.stats.log"
# "<name>.pNN" fits the 128-byte stat name buffer of perctile_stats.c,
# "<name>.window_min" does not
printf -v LONGNAME '%120s' ''
LONGNAME=${LONGNAME// /h}
PERCENTILES='"10"'
for ((i = 11; i < 100; i++)); do
	PERCENTILES+=', "'$i'"'
done
generate_conf
add_conf '
# each too long stat name is reported: keep that out of the test log
global(errorMessagesToStderr.maxNumber="5")
# small queue: the worker stays busy, but little is left to drain at the end
main_queue(queue.size="5000")
# impstats gets rid of one line per millisecond only, so the renderer stays
# at each counter while the main queue worker goes through several messages
ruleset(name="stats" queue.type="fixedArray" queue.size="10" queue.dequeueBatchSize="1"
        queue.dequeueSlowdown="1000") {
	action(type="omfile" file="'$STATSFILE'")
}
module(load="../plugins/impstats/.libs/impstats" interval="1" format="prometheus"
       bracketing="on" ruleset="stats")
module(load="../plugins/imtcp/.libs/imtcp")
input(type="imtcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port")

percentile_stats(name="test_bucket" percentiles=['"$PERCENTILES"'] windowsize="100")

template(name="outfmt" type="string" string="%msg:F,58:2%\n")
if $msg contains "msgnum:" then {
	set $.status = percentile_observe("test_bucket", $hostname, 1);
	action(type="omfile" template="outfmt" file="'$RSYSLOG_OUT_LOG'")
}
'
startup
tcpflood -m 1 -h shortname
wait_for_stats_flush "$STATSFILE"
# keep the counters coming and going while 8 stats runs take place. A run
# must reach the bucket while the counters are linked, which is a matter of
# timing; without the fix the first or second run did.
NUMMESSAGES=1
runs_at_start=$(grep -c 'BEGIN$' <"$STATSFILE")
while [ $(($(grep -c 'BEGIN$' <"$STATSFILE") - runs_at_start)) -lt 8 ]; do
	tcpflood -m 5000 -i $NUMMESSAGES -h $LONGNAME
	NUMMESSAGES=$((NUMMESSAGES + 5000))
done
export NUMMESSAGES
shutdown_when_empty
wait_shutdown
seq_check
custom_content_check 'U__test__bucket__shortname_2E_p50__total 1' "$STATSFILE"
custom_content_check 'U__test__bucket__shortname_2E_window__count__total 1' "$STATSFILE"
exit_test
