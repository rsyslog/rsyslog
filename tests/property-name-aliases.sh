#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Checks message property name resolution and two derived properties:
# - the historic aliases (timereported, source, syslogpriority,
#   syslogpriority-text) render the same value as their canonical names,
#   and names are matched case-insensitively;
# - "!name" and "$!name" both address the JSON tree, while "$!all-json"
#   is a property of its own;
# - pri-text renders "facility.severity", including the RFC 5424 names
#   for facilities 12 (ntp) and 15 (clock); AIX names them aso and caa,
#   so the expected names follow the platform;
# - date.inUTC converts the reported timestamp to UTC.
# Oracle: two fixed RFC 5424 messages produce two exact output lines.
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
template(name="outfmt" type="list") {
	property(name="pri-text")
	constant(value=" ")
	property(name="timereported" dateformat="rfc3339")
	constant(value="=")
	property(name="TIMESTAMP" dateformat="rfc3339")
	constant(value=" utc=")
	property(name="timestamp" dateformat="rfc3339" date.inUTC="on")
	constant(value=" ")
	property(name="source")
	constant(value="=")
	property(name="hostname")
	constant(value=" ")
	property(name="syslogpriority")
	constant(value="=")
	property(name="syslogseverity")
	constant(value=" ")
	property(name="syslogpriority-text")
	constant(value="=")
	property(name="syslogseverity-text")
	constant(value=" ")
	property(name="!k")
	constant(value="=")
	property(name="$!k")
	constant(value=" ")
	property(name="$!all-json")
	constant(value="\n")
}
if $msg contains "probe" then {
	set $!k = "v";
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'
startup
injectmsg_literal '<100>1 2003-08-24T05:14:15.000003+02:00 hostA app - - - probe one'
injectmsg_literal '<123>1 2003-08-24T23:30:00.000000-01:00 hostB app - - - probe two'
shutdown_when_empty
wait_shutdown
if [ "$(uname)" = "AIX" ]; then
	FAC12=aso FAC15=caa
else
	FAC12=ntp FAC15=clock
fi
export EXPECTED="${FAC12}.warning 2003-08-24T05:14:15.000003+02:00=2003-08-24T05:14:15.000003+02:00 utc=2003-08-24T03:14:15.000003+00:00 hostA=hostA 4=4 warning=warning v=v { \"k\": \"v\" }
${FAC15}.err 2003-08-24T23:30:00.000000-01:00=2003-08-24T23:30:00.000000-01:00 utc=2003-08-25T00:30:00.000000+00:00 hostB=hostB 3=3 err=err v=v { \"k\": \"v\" }"
cmp_exact
exit_test
