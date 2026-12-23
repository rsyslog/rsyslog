#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Developed by Adiscon GmbH for the rsyslog testbench.
# Original test added 2015-10-17 by singh.janmejay.
# Licensed under the Apache License, Version 2.0. See COPYING.ASL20.
#
# imptcp with processOnPoller="off" must correctly receive very large (100k)
# octet-counted messages. Oracle: the complete 0..NUMMESSAGES-1
# sequence in the output (seq_check) after the queue is drained.
. ${srcdir:=.}/diag.sh init
# The 32-thread/100k payload stress case overloads TSAN instrumentation; non-TSAN
# lanes still cover it, and TSAN still covers lighter imptcp tests.
skip_TSAN "the 32-thread/100k payload imptcp stress case overloads TSAN instrumentation"
export NUMMESSAGES=20000
generate_conf
add_conf '$MaxMessageSize 100k
# Intentionally allow 100k payloads to exercise large octet-counted frames.
template(name="outfmt" type="string" string="%msg:F,58:2%,%msg:F,58:3%,%msg:F,58:4%\n")

module(load="../plugins/imptcp/.libs/imptcp" threads="32" processOnPoller="off")
input(type="imptcp" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port")

if (prifilt("local0.*")) then {
   action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
}
'
export RS_REDIR="2>/dev/null"
startup
tcpflood -c1 -m$NUMMESSAGES -r -d100000 -P129 -O
wait_file_lines
shutdown_when_empty
wait_shutdown
seq_check 0 $((NUMMESSAGES - 1)) -E -T
exit_test
