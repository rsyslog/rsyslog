#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Feed two windows of 1000 values through percentile_stats and check that the
# stats report for each window shows the expected percentiles, min, max, sum
# and count. Stats reporting is blocked while a batch is processed so that each
# report covers exactly one complete window (reading the stats empties it).
# The bucket is limited to one key. The second name must be rejected while both
# windows of the first name continue to produce their expected percentiles.
# Rejections are counted in ops_overflow and not logged per message.
# With PERCTILE_YAML=1 the bucket is defined through the YAML frontend.

. ${srcdir:=.}/diag.sh init
DELIMITER='|'
BUCKETNAME='test_bucket'
STATNAME='test_stat_name'
# uncomment to test really long statname
#STATNAME='123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890'
if [ "${PERCTILE_YAML:-0}" = 1 ]; then
	# Define the bucket through the YAML frontend (yaml-perctile-simple.sh).
	cat > "${RSYSLOG_DYNNAME}.yaml" <<YAMLEOF
perctile_stats:
  - name: "${BUCKETNAME}"
    percentiles: ["95", "50", "99"]
    windowsize: 1000
    maxcardinality: 1
    delimiter: "${DELIMITER}"
YAMLEOF
	PERCTILE_DEF='include(file="'${RSYSLOG_DYNNAME}'.yaml")'
else
	PERCTILE_DEF='percentile_stats(name="'$BUCKETNAME'"
  percentiles=["95", "50", "99"]
  windowsize="1000"
  maxCardinality="1"
  delimiter="'${DELIMITER}'"
  )'
fi
generate_conf
add_conf '
ruleset(name="stats") {
  action(type="omfile" file="'${RSYSLOG_DYNNAME}'.out.stats.log")
}

module(load="../plugins/impstats/.libs/impstats" interval="1" severity="7" Ruleset="stats" bracketing="on")
#module(load="../plugins/impstats/.libs/impstats" format="json" interval="1" severity="7" Ruleset="stats" bracketing="on")
template(name="outfmt" type="string" string="%$.timestamp% %msg%  val=%$.val%\n")

'"${PERCTILE_DEF}"'

if $msg startswith " msgnum:" then {
  # test with a small window
  set $.val = field($msg, 58, 2);
  set $.status = percentile_observe("'$BUCKETNAME'", "'$STATNAME'", $.val);
  set $.extra = percentile_observe("'$BUCKETNAME'", "ignored", $.val);
  if $.extra == 0 then set $.val = "unexpected-key";
  action(type="omfile" file=`echo $RSYSLOG_OUT_LOG` template="outfmt")
}
'
startup
wait_for_stats_flush ${RSYSLOG_DYNNAME}.out.stats.log
. $srcdir/diag.sh block-stats-flush
shuf -i 1-1000 | sed -e 's/^/injectmsg literal <167>Mar  1 01:00:00 192.0.2.8 tag msgnum:/g' | $TESTTOOL_DIR/diagtalker -p$IMDIAG_PORT || error_exit  $?
wait_queueempty
# Wait for the complete report: imdiag returns when the cycle starts, and a
# message of the second batch processed before the bucket is read would land
# in the first window (seen as window_count=1001 on fedora_44).
. $srcdir/diag.sh allow-single-stats-flush-after-block-and-wait-for-it "${RSYSLOG_DYNNAME}.out.stats.log"

shuf -i 1001-2000 | sed -e 's/^/injectmsg literal <167>Mar  1 01:00:00 192.0.2.8 tag msgnum:/g' | $TESTTOOL_DIR/diagtalker -p$IMDIAG_PORT || error_exit  $?
# Reading the stats empties the percentile window. Process the whole second
# batch before reporting resumes, otherwise a report taken mid-batch splits
# the window and p95=1950 never appears (seen under valgrind).
wait_queueempty
. $srcdir/diag.sh await-stats-flush-after-block
wait_for_stats_flush ${RSYSLOG_DYNNAME}.out.stats.log

echo doing shutdown
shutdown_when_empty
wait_shutdown
check_not_present "unexpected-key" "$RSYSLOG_OUT_LOG"
# every rejected observation of the second name is counted, none is logged
custom_content_check "${BUCKETNAME}.ops_overflow=2000" "${RSYSLOG_DYNNAME}.out.stats.log"
check_not_present "perctile_obs(): name" "${RSYSLOG_DYNNAME}.started"
custom_content_check "${STATNAME}${DELIMITER}p95=950" "${RSYSLOG_DYNNAME}.out.stats.log"
custom_content_check "${STATNAME}${DELIMITER}p50=500" "${RSYSLOG_DYNNAME}.out.stats.log"
custom_content_check "${STATNAME}${DELIMITER}p99=990" "${RSYSLOG_DYNNAME}.out.stats.log"
custom_content_check "${STATNAME}${DELIMITER}window_min=1" "${RSYSLOG_DYNNAME}.out.stats.log"
custom_content_check "${STATNAME}${DELIMITER}window_max=1000" "${RSYSLOG_DYNNAME}.out.stats.log"
custom_content_check "${STATNAME}${DELIMITER}window_sum=500500" "${RSYSLOG_DYNNAME}.out.stats.log"
custom_content_check "${STATNAME}${DELIMITER}window_count=1000" "${RSYSLOG_DYNNAME}.out.stats.log"

custom_content_check "${STATNAME}${DELIMITER}p95=1950" "${RSYSLOG_DYNNAME}.out.stats.log"
custom_content_check "${STATNAME}${DELIMITER}p50=1500" "${RSYSLOG_DYNNAME}.out.stats.log"
custom_content_check "${STATNAME}${DELIMITER}p99=1990" "${RSYSLOG_DYNNAME}.out.stats.log"
custom_content_check "${STATNAME}${DELIMITER}window_min=1001" "${RSYSLOG_DYNNAME}.out.stats.log"
custom_content_check "${STATNAME}${DELIMITER}window_max=2000" "${RSYSLOG_DYNNAME}.out.stats.log"
custom_content_check "${STATNAME}${DELIMITER}window_sum=1500500" "${RSYSLOG_DYNNAME}.out.stats.log"
custom_content_check "${STATNAME}${DELIMITER}window_count=1000" "${RSYSLOG_DYNNAME}.out.stats.log"

exit_test
