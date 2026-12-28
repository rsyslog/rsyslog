#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# added 2014-11-05 by Rgerhards
# This file is part of the rsyslog project, released  under ASL 2.0
#
# Verify IPv6 UDP forwarding to a non-standard receiver port. The receiver and
# sender-side tcpflood listener both publish dynamic ports via port files;
# success is proved by receiving the full ordered sequence over UDP.
# The UDP hop gives no delivery signal, so before either instance is stopped
# the test waits until the receiver's output file has all lines; if they
# never arrive, that wait fails the test after the harness timeout.
echo ===============================================================================
echo \[sndrcv_udp_nonstdpt_v6.sh\]: testing sending and receiving via udp

# uncomment for debugging support:
. ${srcdir:=.}/diag.sh init
. $srcdir/diag.sh check-ipv6-available
# start up the instances
#export RSYSLOG_DEBUG="debug nostdout noprintmutexaction"
export RSYSLOG_DEBUGLOG="log"
generate_conf
export PORT_RCVR_FILE="${RSYSLOG_DYNNAME}.imudp_port"
add_conf '
module(load="../plugins/imudp/.libs/imudp")
# then SENDER sends to this port (not tcpflood!)
input(type="imudp" address="::1" port="0" listenPortFileName="'$PORT_RCVR_FILE'")

template(name="outfmt" type="string" string="%msg:F,58:2%\n")
:msg, contains, "msgnum:" action(type="omfile" file=`echo $RSYSLOG_OUT_LOG` template="outfmt")
'
startup
assign_file_content PORT_RCVR "$PORT_RCVR_FILE"
export RSYSLOG_DEBUGLOG="log2"
#valgrind="valgrind"
generate_conf 2
add_conf '
module(load="../plugins/imtcp/.libs/imtcp")
# this listener is for message generation by the test framework!
input(type="imtcp" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port")

action(type="omfwd"
       target="::1" port=`echo $PORT_RCVR`
       protocol="udp" udp.sendDelay="1")
' 2
startup 2

# now inject the messages into instance 2. It will connect to instance 1,
# and that instance will record the data.
tcpflood -m500 -i1
# UDP hop: wait until the receiver has written everything
wait_file_lines "$RSYSLOG_OUT_LOG" 500
# shut down sender when everything is sent, receiver continues to run concurrently
shutdown_when_empty 2
wait_shutdown 2
# now it is time to stop the receiver as well
shutdown_when_empty
wait_shutdown

# do the final check
seq_check 1 500

unset PORT_RCVR # TODO: move to exit_test()?
exit_test
