#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Renders every part of the $NOW family of system properties, in local
# time and in UTC, plus $uptime. The local zone is set 6:30 behind UTC and
# the fake clock to 2016-01-02 23:50 local time, so that date, weekday,
# hour, half hour and quarter hour all differ between the two zones.
# Oracle: the output line must match the expected text exactly; faketime
# pins the clock, so no tolerance is needed. $uptime depends on the host
# and is only checked to be a decimal number (or the documented text on
# platforms without an uptime source).
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
template(name="outfmt" type="string" string="%$now% %$year%-%$month%-%$day% %$hour%:%$minute% h%$hhour% q%$qhour% w%$wday%|%$now-utc% %$year-utc%-%$month-utc%-%$day-utc% %$hour-utc%:%$minute-utc% h%$hhour-utc% q%$qhour-utc% w%$wday-utc%\n")
template(name="uptimefmt" type="string" string="uptime=%$uptime%\n")
:msg, contains, "msgnum:" {
	action(type="omfile" template="outfmt" file="'$RSYSLOG_OUT_LOG'")
	action(type="omfile" template="uptimefmt" file="'$RSYSLOG_DYNNAME'.uptime")
}
'

. $srcdir/faketime_common.sh

export TZ=TEST+06:30

FAKETIME='2016-01-02 23:50:00' startup
injectmsg 0 1
shutdown_when_empty
wait_shutdown
export EXPECTED="2016-01-02 2016-01-02 23:50 h01 q03 w6|2016-01-03 2016-01-03 06:20 h00 q01 w0"
cmp_exact

if ! grep -qE '^uptime=([0-9]+|UPTIME NOT available on this system)$' "$RSYSLOG_DYNNAME.uptime"; then
	echo "unexpected \$uptime output:"
	cat "$RSYSLOG_DYNNAME.uptime"
	error_exit 1
fi
exit_test
