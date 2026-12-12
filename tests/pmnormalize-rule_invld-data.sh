#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# added 2019-04-10 by Rainer Gerhards, released under ASL 2.0
# Verify that a message the pmnormalize rule cannot parse reports the
# ln_normalize error and, as it is the only parser of the ruleset, is
# discarded ("could not be processed by any parser") instead of reaching the
# ruleset's action. Oracle after synchronized shutdown: the error text is in
# the default-ruleset output and the ruleset's output holds only the marker
# message that the rule accepts, which proves the listener and action work.
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
module(load="../plugins/imtcp/.libs/imtcp")
module(load="../plugins/pmnormalize/.libs/pmnormalize")

input(type="imtcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port" ruleset="ruleset")
parser(name="custom.pmnormalize" type="pmnormalize" undefinedPropertyError="on"
	rule="rule=:<%pri:number%> %fromhost-ip:ipv4% %hostname:word% %syslogtag:char-to:\\x3a%: %msg:rest%")

template(name="test" type="string" string="%msg%\n")

ruleset(name="ruleset" parser="custom.pmnormalize") {
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="test")
}
action(type="omfile" file="'$RSYSLOG_DYNNAME'.othermsg")
'
startup
tcpflood -m1 -M "\"<abc> 127.0.0.1 ubuntu tag1: this is a test message\""
tcpflood -m1 -M "\"<13> 127.0.0.1 ubuntu tag1: marker message\""
shutdown_when_empty
wait_shutdown
content_check "marker message"
check_not_present "this is a test message"
content_check --regex "error .* during ln_normalize" $RSYSLOG_DYNNAME.othermsg

exit_test
