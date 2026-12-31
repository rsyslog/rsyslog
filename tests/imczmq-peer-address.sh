#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Intent: imczmq must record the transport peer of each received frame as
# fromhost/fromhost-ip instead of the local host name, also when frames of
# several peers alternate. Two omczmq actions in a second instance send each
# message over TCP to one imczmq PULL socket on 127.0.0.1, one of them from the
# source address 127.0.0.2. The system assigns the port when imczmq binds the socket, and the test reads it from the
# running process, so no other test can take it in between.
# Oracle: each record shows the address of its own sender in fromhost and
# fromhost-ip (the ZeroMQ "Peer-Address" frame metadata). Before the fix fromhost
# carried the local host name. The text of the message names the source address,
# so a mix-up of two peers is visible, and there are several records per peer,
# because imczmq keeps the addresses. The order of the peers is not defined, so
# the records are sorted. wait_file_lines only waits for delivery; no timing
# threshold is part of the verdict.
. ${srcdir:=.}/diag.sh init
[ -f ../contrib/imczmq/.libs/imczmq.so ] || skip_test "imczmq not built"
[ -f ../contrib/omczmq/.libs/omczmq.so ] || skip_test "omczmq not built"
generate_conf
add_conf '
module(load="../contrib/imczmq/.libs/imczmq")
template(name="out" type="string" string="%fromhost%|%fromhost-ip%|%rawmsg%\n")
input(type="imczmq" socktype="PULL" endpoints="@tcp://127.0.0.1:*" ruleset="rcv")
ruleset(name="rcv") {
    action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="out")
}
'
startup
assign_single_tcp_listener_port PORT_ZMQ
generate_conf 2
add_conf '
module(load="../contrib/omczmq/.libs/omczmq")
template(name="fwd1" type="string" string="127.0.0.1%msg%")
template(name="fwd2" type="string" string="127.0.0.2%msg%")
if $msg contains "msgnum:" then {
    action(type="omczmq" socktype="PUSH" endpoints=">tcp://127.0.0.1:'$PORT_ZMQ'" template="fwd1")
    action(type="omczmq" socktype="PUSH" endpoints=">tcp://127.0.0.2:0;127.0.0.1:'$PORT_ZMQ'" template="fwd2")
}
' 2
startup 2
injectmsg2 0 3
wait_file_lines "$RSYSLOG_OUT_LOG" 6
shutdown_when_empty 2
wait_shutdown 2
shutdown_when_empty
wait_shutdown
export EXPECTED='127.0.0.1|127.0.0.1|127.0.0.1 msgnum:00000000:
127.0.0.1|127.0.0.1|127.0.0.1 msgnum:00000001:
127.0.0.1|127.0.0.1|127.0.0.1 msgnum:00000002:
127.0.0.2|127.0.0.2|127.0.0.2 msgnum:00000000:
127.0.0.2|127.0.0.2|127.0.0.2 msgnum:00000001:
127.0.0.2|127.0.0.2|127.0.0.2 msgnum:00000002:'
LC_ALL=C sort "$RSYSLOG_OUT_LOG" >"$RSYSLOG_DYNNAME.sorted"
cmp_exact "$RSYSLOG_DYNNAME.sorted"
exit_test
