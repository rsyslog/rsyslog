#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Developed by Adiscon GmbH for the rsyslog testbench.
# Licensed under the Apache License, Version 2.0. See COPYING.ASL20.
#
# UDP round trip between two rsyslog instances on loopback. The receiver
# listens with imudp on a dynamically assigned port (port="0", published via
# a port file); the sender forwards everything it gets over its imtcp input
# (fed by tcpflood, 50 messages) to that port with a plain UDP action.
# Oracle: after both instances are shut down the receiver's output must hold
# the sequence 1..50 (seq_check 1 50).
# Synchronization: the UDP hop gives no delivery signal, so before either
# instance is stopped the test waits until the receiver's output file has
# all 50 lines (wait_file_lines). Stopping the sender earlier could drop
# messages that are still on their way. If the lines never arrive, the wait
# fails the test after the harness timeout; that bound is hang protection
# only. UDP can lose datagrams, so the send rate is limited (-b1 -W1); a
# failure therefore points to a real problem only if it is reproducible.
# Skipped unless run as root (historic requirement of this test).
# added 2009-11-11 by Rgerhards
echo ===============================================================================
echo \[sndrcv_udp.sh\]: testing sending and receiving via udp
# this test is only run with root privileges, skip otherwise
if [ "$(id -u)" != "0" ]; then
    echo "SKIP: must run as root"
    exit 77
fi
export TCPFLOOD_EXTRA_OPTS="-b1 -W1"

# uncomment for debugging support:
. ${srcdir:=.}/diag.sh init
# start up the instances
#export RSYSLOG_DEBUG="debug nostdout noprintmutexaction"
export RSYSLOG_DEBUGLOG="log"
generate_conf
export PORT_RCVR_FILE="${RSYSLOG_DYNNAME}.imudp_port"
add_conf '
module(load="../plugins/imudp/.libs/imudp")
input(type="imudp" address="127.0.0.1" port="0" listenPortFileName="'$PORT_RCVR_FILE'")

$template outfmt,"%msg:F,58:2%\n"
$template dynfile,"'$RSYSLOG_OUT_LOG'" # trick to use relative path names!
:msg, contains, "msgnum:" ?dynfile;outfmt
'
startup
assign_file_content PORT_RCVR "$PORT_RCVR_FILE"
export RSYSLOG_DEBUGLOG="log2"
#valgrind="valgrind"
generate_conf 2
add_conf '
module(load="../plugins/imtcp/.libs/imtcp")
# this listener is for message generation by the test framework!
input(type="imtcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port")

*.*	@127.0.0.1:'$PORT_RCVR'
' 2
startup 2

# now inject the messages into instance 2. It will connect to instance 1,
# and that instance will record the data.
tcpflood -m50 -i1
# UDP hop: wait until the receiver has written everything
wait_file_lines "$RSYSLOG_OUT_LOG" 50
# shut down sender when everything is sent, receiver continues to run concurrently
shutdown_when_empty 2
wait_shutdown 2
# now it is time to stop the receiver as well
shutdown_when_empty
wait_shutdown

# do the final check
seq_check 1 50

unset PORT_RCVR # TODO: move to exit_test()?
exit_test
