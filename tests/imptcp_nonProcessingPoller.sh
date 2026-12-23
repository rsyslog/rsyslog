#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Developed by Adiscon GmbH for the rsyslog testbench.
# Original test added 2015-10-16 by singh.janmejay.
# Licensed under the Apache License, Version 2.0. See COPYING.ASL20.
#
# Test imptcp's helper-worker receive path with processOnPoller disabled.
# A single tcpflood connection sends a large numbered stream while 32 helpers
# are available; the oracle is that the output contains the complete
# 0..NUMMESSAGES-1 sequence. This preserves coverage for races in per-session
# parser state when all socket data processing is delegated away from the
# poller thread.
. ${srcdir:=.}/diag.sh init
export NUMMESSAGES=20000
generate_conf
add_conf '
$MaxMessageSize 10k
template(name="outfmt" type="string" string="%msg:F,58:2%,%msg:F,58:3%,%msg:F,58:4%\n")

module(load="../plugins/imptcp/.libs/imptcp" threads="32" processOnPoller="off")
input(type="imptcp" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port")

if (prifilt("local0.*")) then {
   action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'
startup
tcpflood -c1 -m $NUMMESSAGES -r -d10000 -P129 -O
wait_file_lines
shutdown_when_empty
wait_shutdown
seq_check 0 $((NUMMESSAGES - 1)) -E
exit_test
