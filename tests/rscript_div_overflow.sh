#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# part of the rsyslog project, released under ASL 2.0
# Regression test for RainerScript integer division and modulo overflow
# (GHSA-5jgv-q7cm-r622, audit SCRIPT-V1, OSS scan ANT-2026-P0MQRGWV).
#
# Intent: "/" and "%" used to guard only a zero divisor. The C operations
# LLONG_MIN / -1 and LLONG_MIN % -1 overflow and raise SIGFPE on x86-64,
# which killed rsyslogd. The fix computes a divisor of -1 without the
# hardware divide: LLONG_MIN / -1 wraps to LLONG_MIN, any x % -1 is 0.
#
# Both evaluation paths are covered:
# - run time: the operands come from the message text (field() + cnum()),
#   so the expression is evaluated per message;
# - config load: constant operands are folded by the optimizer.
# Oracle: rsyslogd survives (shutdown succeeds) and the output file holds
# the exact expected results; a SIGFPE crash makes wait_shutdown or
# content_check fail. Ordinary division results are checked as a control.
# The message text is converted with str2num(), which must read
# -9223372036854775808 exactly and saturate an overlong digit string at
# the int64 range instead of overflowing (the UBSan lane checks this).
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
template(name="outfmt" type="string"
	 string="%$!d%,%$!m%,%$!cd%,%$!cm%,%$!n%,%$!z%\n")

if $msg contains "DIVTEST" then {
	set $!a = cnum(field($msg, 58, 2));
	set $!b = cnum(field($msg, 58, 3));
	set $!d = $!a / $!b;
	set $!m = $!a % $!b;
	set $!cd = (-9223372036854775807 - 1) / -1;
	set $!cm = (-9223372036854775807 - 1) % -1;
	set $!n = 7 / -1;
	set $!z = $!a / 0;
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'
startup
injectmsg_literal '<13>Dec  8 08:00:00 host tag: DIVTEST:-9223372036854775808:-1'
injectmsg_literal '<13>Dec  8 08:00:00 host tag: DIVTEST:-7:2'
injectmsg_literal '<13>Dec  8 08:00:00 host tag: DIVTEST:99999999999999999999:1'
shutdown_when_empty
wait_shutdown
export EXPECTED='-9223372036854775808,0,-9223372036854775808,0,-7,0
-3,-1,-9223372036854775808,0,-7,0
9223372036854775807,0,-9223372036854775808,0,-7,0'
cmp_exact
exit_test
