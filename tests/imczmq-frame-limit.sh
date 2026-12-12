#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Intent: imczmq must not accept ZeroMQ frames larger than the global
# maxMessageSize. omczmq in the same instance sends an oversized frame (template
# with a 4000-byte constant) and then small frames to an imczmq PULL socket. All
# of them use the same omczmq socket. The transport is ipc, so that the test
# needs no TCP port; libzmq applies the limit to both in the same way.
# Oracle: a small record arrives, and the oversized one does not (libzmq drops
# frames above ZMQ_MAXMSGSIZE, maxMessageSize plus 1024 bytes of headroom, and
# closes that connection). ZeroMQ keeps the order of frames on one connection,
# so without the limit the oversized record is always written before the first
# small one, and its absence at that point is proof that it was refused.
# A small frame can be lost when libzmq closes the connection, so the test
# sends a new one every 200 ms until one arrives, with a limit of 60 seconds.
. ${srcdir:=.}/diag.sh init
[ -f ../contrib/imczmq/.libs/imczmq.so ] || skip_test "imczmq not built"
[ -f ../contrib/omczmq/.libs/omczmq.so ] || skip_test "omczmq not built"
ZMQ_ENDPOINT="ipc://$RSYSLOG_DYNNAME.zmq"
BIG=$(printf 'B%.0s' $(seq 1 4000))
generate_conf
add_conf '
global(maxMessageSize="1024")
module(load="../contrib/imczmq/.libs/imczmq")
module(load="../contrib/omczmq/.libs/omczmq")
template(name="fwd" type="string" string="%$.frame%")
template(name="out" type="string" string="%rawmsg:1:9%\n")
input(type="imczmq" socktype="PULL" endpoints="@'$ZMQ_ENDPOINT'" ruleset="rcv")
ruleset(name="rcv") {
    action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="out")
}
if $msg contains "msgnum:" then {
    if $msg contains "msgnum:00000000:" then {
        set $.frame = "BIGFRAME '$BIG'";
    } else {
        set $.frame = "small" & $msg;
    }
    action(type="omczmq" socktype="PUSH" endpoints=">'$ZMQ_ENDPOINT'" template="fwd")
}
'
startup
injectmsg 0 1
for i in $(seq 1 300); do
	injectmsg $i 1
	$TESTTOOL_DIR/msleep 200
	if [ -f "$RSYSLOG_OUT_LOG" ] && grep -q "^small msg" "$RSYSLOG_OUT_LOG"; then break; fi
done
shutdown_when_empty
wait_shutdown
if grep -q BIGFRAME "$RSYSLOG_OUT_LOG"; then
	echo "FAIL: oversized ZeroMQ frame was accepted"
	cat "$RSYSLOG_OUT_LOG"
	error_exit 1
fi
content_check "small msg"
exit_test
