#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Regression test: a ruleset whose only parser is pmdb2diag must hand a valid
# MSG part to the rest of the pipeline. pmdb2diag used to accept messages
# without setting the MSG offset, so %msg% and modules working on MSG (here
# mmanon) did not see the record text.
#
# Stimulus: three DB2-like lines (two with IPv4 literals, one long without)
# sent over one TCP connection to a ruleset with pmdb2diag as its only
# parser, mmanon (defaults: zero 16 bits) and an omfile action rendering %msg%.
# Oracle: the output holds exactly the raw records (pmdb2diag does not request
# PRI parsing, so "<134>" stays part of MSG) with the addresses anonymized.
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
module(load="../plugins/imtcp/.libs/imtcp")
module(load="../contrib/pmdb2diag/.libs/pmdb2diag")
module(load="../plugins/mmanon/.libs/mmanon")
input(type="imtcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port" ruleset="db2")
parser(type="pmdb2diag" name="db2.only")
template(name="outfmt" type="string" string="%msg%\n")
ruleset(name="db2" parser="db2.only") {
	action(type="mmanon")
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}'
HEAD='2015-05-06-16.53.26.989430+120 E1876227378A1702     LEVEL: Critical PID     : 4390941              TID : 89500          PROC : db2sysc 0 '
PAD=$(printf 'V%.0s' $(seq 1 500))
{
	printf '<134>%sclient=172.16.5.5 server=10.9.8.7\n' "$HEAD"
	printf '<134>%sclient=172.16.5.5 server=10.9.8.7\n' "$HEAD"
	printf '<134>%sno-address-here %s\n' "$HEAD" "$PAD"
} > "$RSYSLOG_DYNNAME.input"
startup
tcpflood -I "$RSYSLOG_DYNNAME.input"
shutdown_when_empty
wait_shutdown

export EXPECTED="<134>${HEAD}client=172.16.0.0 server=10.9.0.0
<134>${HEAD}client=172.16.0.0 server=10.9.0.0
<134>${HEAD}no-address-here ${PAD}"
cmp_exact
exit_test
