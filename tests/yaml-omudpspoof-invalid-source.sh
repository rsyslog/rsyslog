#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# YAML companion of omudpspoof-invalid-source.sh: the sender config,
# including the sourceTemplate parameter of both omudpspoof actions, comes
# from YAML. One action uses the invalid source "not-an-ip", the other
# 127.0.0.1; the receiver is a RainerScript imudp instance.
# Oracle: every message arrives exactly once (seq_check fails on duplicates
# from the invalid action), the module error is logged exactly once and the
# action framework logs no per-message "message lost" error.
# Raw sockets need root.
# This file is part of the rsyslog project, released under ASL 2.0.
echo This test must be run as root [raw socket access required]
if [ "$EUID" -ne 0 ]; then
    exit 77
fi
. ${srcdir:=.}/diag.sh init
export NUMMESSAGES=20
export TCPFLOOD_EXTRA_OPTS="-b1 -W1"
generate_conf
add_conf '
module(load="../plugins/imudp/.libs/imudp")
input(type="imudp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.udp.port")

template(name="outfmt" type="string" string="%msg:F,58:2%\n")
:msg, contains, "msgnum:" action(type="omfile" template="outfmt" file="'$RSYSLOG_OUT_LOG'")
'
startup
assign_file_content UDP_PORT "$RSYSLOG_DYNNAME.udp.port"

generate_conf 2
add_conf '
action(type="omfile" file="'$RSYSLOG2_OUT_LOG'")
include(file="'"${RSYSLOG_DYNNAME}"'.yaml")
' 2
cp -f "$srcdir/testsuites/yaml-omudpspoof-invalid-source.yaml" "${RSYSLOG_DYNNAME}.yaml"
sed -i \
    -e "s|@TCPFLOOD_PORT@|$TCPFLOOD_PORT|g" \
    -e "s|@PORT_UDP@|$UDP_PORT|g" \
    "${RSYSLOG_DYNNAME}.yaml"
startup 2
tcpflood -m$NUMMESSAGES -i1
wait_file_lines "$RSYSLOG_OUT_LOG" $NUMMESSAGES
shutdown_when_empty 2
wait_shutdown 2
shutdown_when_empty
wait_shutdown
seq_check 1 $NUMMESSAGES
content_count_check "source address 'not-an-ip' is not a valid IPv4 address" 1 "$RSYSLOG2_OUT_LOG"
content_count_check "message lost, could not be processed" 0 "$RSYSLOG2_OUT_LOG"
exit_test
