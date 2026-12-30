#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Checks that imfile restarts the maxLinesPerMinute count at a new minute
# when maxBytesPerMinute is set on the same input. Two lines, which is the
# full line quota, are written and awaited. After the wall-clock minute has
# changed, two more lines are written. The test passes if they show up in
# the omfile output as well; it fails if the quota of the first minute is
# still in effect and they are discarded. The byte limit is far above what
# the test writes, so only the line limit can discard anything.
# Note: the test has to wait for the next minute, which takes up to 60s.
# This is part of the rsyslog testbench, licensed under ASL 2.0
. ${srcdir:=.}/diag.sh init
mkdir "$RSYSLOG_DYNNAME.work"
generate_conf
add_conf '
global(workDirectory="./'$RSYSLOG_DYNNAME'.work")
module(load="../plugins/imfile/.libs/imfile")
input(type="imfile" File="./'$RSYSLOG_DYNNAME'.input" Tag="file:"
	maxLinesPerMinute="2" maxBytesPerMinute="1000000")

template(name="outfmt" type="string" string="%msg%\n")
if $msg contains "per-minute-limit-" then
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
'
# make sure file exists when rsyslog starts up
touch "$RSYSLOG_DYNNAME.input"
startup

printf 'per-minute-limit-first-1\nper-minute-limit-first-2\n' >> "$RSYSLOG_DYNNAME.input"
content_check_with_count "per-minute-limit-first-" 2 60

# imfile's rate limiting minute is time(NULL) / 60
first_minute=$(( $(date +%s) / 60 ))
while [ $(( $(date +%s) / 60 )) -eq $first_minute ]; do
	./msleep 1000
done

printf 'per-minute-limit-second-1\nper-minute-limit-second-2\n' >> "$RSYSLOG_DYNNAME.input"
content_check_with_count "per-minute-limit-second-" 2 30

shutdown_when_empty
wait_shutdown
exit_test
