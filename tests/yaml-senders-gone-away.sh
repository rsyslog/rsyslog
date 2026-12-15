#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# part of the rsyslog project, released under ASL 2.0
# YAML companion for senders-gone-away.sh (sender-tracking expiry sweep).
#
# Intent: the YAML frontend must pass the global sender-tracking settings
# (senders.keeptrack, senders.timeoutAfter, senders.reportGoneAway) and
# janitor.interval to the same backend, so the janitor expires a tracked
# imtcp sender exactly as with RainerScript.
#
# Setup: global section, imtcp input and its ruleset come from
# testsuites/yaml-senders-gone-away.yaml; the default ruleset (RainerScript)
# only captures the janitor's internal "removing sender" message. The
# janitor interval unit is minutes, so this test runs a bit over a minute.
# Oracle: wait_content sees the expiry message (no fixed sleep), and a
# second message sent after the sweep is still delivered (2 msgnum lines).
. ${srcdir:=.}/diag.sh init
require_plugin imtcp
require_yaml_support
export TB_TEST_TIMEOUT=180
generate_conf
sed -e "s|@DYNNAME@|${RSYSLOG_DYNNAME}|g" -e "s|@OUT_LOG@|${RSYSLOG_OUT_LOG}|g" \
    "${srcdir}/testsuites/yaml-senders-gone-away.yaml" > "${TESTCONF_NM}.yaml"
add_conf '
include(file="'"${TESTCONF_NM}"'.yaml")
template(name="internalfmt" type="string" string="%msg%\n")
if $msg contains "from connection table, last seen at" then
	action(type="omfile" file="'$RSYSLOG2_OUT_LOG'" template="internalfmt")
'
startup
assign_tcpflood_port "${RSYSLOG_DYNNAME}.tcpflood_port"
tcpflood -m1
wait_content "from connection table, last seen at" "$RSYSLOG2_OUT_LOG"
tcpflood -m1 -i1
shutdown_when_empty
wait_shutdown
content_count_check "msgnum:" 2
exit_test
