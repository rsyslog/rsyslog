#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Developed by Adiscon GmbH for the rsyslog testbench.
# Original test added 2015-10-17 by singh.janmejay.
# Licensed under the Apache License, Version 2.0. See COPYING.ASL20.
#
# imptcp with processOnPoller="off" must correctly receive very large (100k)
# octet-counted messages. Oracle: the complete 0..NUMMESSAGES-1
# sequence in the output after the queue is drained, and for each message
# exactly as many payload bytes as tcpflood declared (seq_check -E). The
# largest message (100000 payload bytes plus header) is below the message size
# limit of 100k = 102400 bytes, so a short payload is always an error and
# seq_check must not be given -T, which would accept it.
# The run is CPU bound: the template scans each payload several times. 5000
# messages (about 250 MB) keep it far below the 90 s wait limit also in a
# coverage build on a loaded machine; 20000 did not.
. ${srcdir:=.}/diag.sh init
# The 32-thread/100k payload stress case overloads TSAN instrumentation; non-TSAN
# lanes still cover it, and TSAN still covers lighter imptcp tests.
skip_TSAN "the 32-thread/100k payload imptcp stress case overloads TSAN instrumentation"
export NUMMESSAGES=5000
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
seq_check 0 $((NUMMESSAGES - 1)) -E
exit_test
