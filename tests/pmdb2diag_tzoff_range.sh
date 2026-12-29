#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Regression test for ANT-2026-WMA8BZER: pmdb2diag stored the DB2 time zone
# offset (minutes) without a range check, and date-tzoffshour/date-tzoffsmin
# later used the hour and minute as indexes into a 100-entry table.
# Stimulus: one record with offset +6600 (110 hours), a valid control record
# with +120, and a record without any zone, each on one line (header and PID
# line joined, so imtcp keeps it as one message), into the parser chain
# [pmdb2diag, rfc3164]. The records keep LEVEL at the same column.
# timepos="4": pmdb2diag counts timepos from the start of the raw message
# (PRI included), levelpos from after the PRI.
# Oracle: rsyslogd survives (UBSan aborts on the unfixed code with "index 110
# out of bounds"); pmdb2diag keeps the out-of-range record (its PID becomes
# PROCID) but does not take its timestamp (the year is the reception year,
# not 2015); the control record is rendered as 2015 +02:00 with its PID; the
# record without a zone keeps the old behaviour (2015, +00:00).
. ${srcdir:=.}/diag.sh init
require_plugin imtcp
export NUMMESSAGES=3
export QUEUE_EMPTY_CHECK_FUNC=wait_file_lines
generate_conf
add_conf '
module(load="../plugins/imtcp/.libs/imtcp")
module(load="../contrib/pmdb2diag/.libs/pmdb2diag")
input(type="imtcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port" ruleset="testing")
'
if [ "${USE_YAML:-no}" = "yes" ]; then
	cat > "$RSYSLOG_DYNNAME.yaml" <<YAMLEOF
parsers:
  - name: db2.diag.tz
    type: pmdb2diag
    timeformat: "%Y-%m-%d-%H.%M.%S."
    timepos: "4"
    levelpos: "59"
    pidstarttoprogstartshift: "49"

templates:
  - name: outfmt
    type: string
    string: "%timereported:::date-year% %timereported:::date-tzoffsdirection%%timereported:::date-tzoffshour%:%timereported:::date-tzoffsmin% %procid%\\n"

rulesets:
  - name: testing
    parser: ["db2.diag.tz", "rsyslog.rfc3164"]
    actions:
      - type: omfile
        file: "$RSYSLOG_OUT_LOG"
        template: outfmt
YAMLEOF
	add_conf '
include(file="'$RSYSLOG_DYNNAME'.yaml")
'
else
	add_conf '
parser(type="pmdb2diag" timeformat="%Y-%m-%d-%H.%M.%S." timepos="4" levelpos="59" pidstarttoprogstartshift="49" name="db2.diag.tz")
template(name="outfmt" type="string" string="%timereported:::date-year% %timereported:::date-tzoffsdirection%%timereported:::date-tzoffshour%:%timereported:::date-tzoffsmin% %procid%\n")

ruleset(name="testing" parser=["db2.diag.tz", "rsyslog.rfc3164"]) {
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'
fi

startup
tcpflood -m1 -M "\"<14>2015-05-06-16.53.26.989402+6600 E1876227378A1702    LEVEL: Info PID     : 4390948              TID : 89500          PROC : db2sysc 0\""
tcpflood -m1 -M "\"<14>2015-05-06-16.53.26.989430+120 E1876227378A1702     LEVEL: Info PID     : 4390941              TID : 89500          PROC : db2sysc 0\""
tcpflood -m1 -M "\"<14>2015-05-06-16.53.26.989431 E1876227378A1702         LEVEL: Info PID     : 4390949              TID : 89500          PROC : db2sysc 0\""
shutdown_when_empty
wait_shutdown

content_check '2015 +02:00 4390941'
content_check '2015 +00:00 4390949'
if ! command grep -qE '^[0-9]{4} [+-][0-9]{2}:[0-9]{2} 4390948$' "$RSYSLOG_OUT_LOG"; then
	echo "FAIL: out-of-range offset record was not kept by pmdb2diag (PID missing)"
	cat "$RSYSLOG_OUT_LOG"
	error_exit 1
fi
if command grep -q '^2015 .* 4390948$' "$RSYSLOG_OUT_LOG"; then
	echo "FAIL: timestamp of the out-of-range offset record was used"
	cat "$RSYSLOG_OUT_LOG"
	error_exit 1
fi
exit_test
