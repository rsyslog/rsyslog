#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# Verifies the omudpspoof "mtu" range check: 68 is the smallest MTU every
# IPv4 link must support and 65535 the largest IPv4 packet. Values below
# about 28 left no room for fragment payload, so fragmented sends could
# not make progress; the check rejects everything outside 68..65535.
# Oracle: both out-of-range actions are rejected at config load with the
# range error, while the boundary values 68 and 65535 load without it
# (exactly two error lines). No packets are sent, so root is not needed.
# This file is part of the rsyslog project, released under ASL 2.0.
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
module(load="../plugins/omudpspoof/.libs/omudpspoof")

action(type="omfile" file="'$RSYSLOG_OUT_LOG'")
action(type="omudpspoof" target="127.0.0.1" mtu="67")
action(type="omudpspoof" target="127.0.0.1" mtu="68")
action(type="omudpspoof" target="127.0.0.1" mtu="65535")
action(type="omudpspoof" target="127.0.0.1" mtu="65536")
'
startup
shutdown_when_empty
wait_shutdown
content_check "omudpspoof: mtu 67 is outside the valid range 68..65535"
content_check "omudpspoof: mtu 65536 is outside the valid range 68..65535"
content_count_check "is outside the valid range" 2
exit_test
