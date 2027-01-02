#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# added 2013-12-10 by Rgerhards
# Verify RELP forwarding with TLS enabled. The imrelp receiver binds an
# ephemeral IPv4 listener and the testbench discovers that bound port after
# startup, avoiding the get_free_port race before the omrelp sender connects.
#
# The receiver sets tls.authmode="anon" with compatibility.defaults.secure=
# "strict", the sender sets no mode. librelp does not know the name "anon", so
# imrelp must translate it when it creates the listener. Before, it reported
# "invalid auth mode" and did not listen. The sender proves that a missing mode
# still works with the default policy. Oracle: all messages arrive.
# This file is part of the rsyslog project, released under ASL 2.0
# uncomment for debugging support:
. ${srcdir:=.}/diag.sh init
# start up the instances
#export RSYSLOG_DEBUG="debug nostdout noprintmutexaction"
export RSYSLOG_DEBUGLOG="log"
generate_conf
add_conf '
global(compatibility.defaults.secure="strict")
module(load="../plugins/imrelp/.libs/imrelp")
# then SENDER sends to this port (not tcpflood!)
input(type="imrelp" address="127.0.0.1" port="0" tls="on" tls.authmode="anon")

$template outfmt,"%msg:F,58:2%\n"
:msg, contains, "msgnum:" action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
'
startup
assign_single_tcp_listener_port PORT_RCVR
export RSYSLOG_DEBUGLOG="log2"
#valgrind="valgrind"
generate_conf 2
add_conf '
module(load="../plugins/omrelp/.libs/omrelp")

action(type="omrelp" target="127.0.0.1" port="'$PORT_RCVR'" tls="on")
' 2
startup 2

# now inject the messages into instance 2. It will connect to instance 1,
# and that instance will record the data.
injectmsg2 1 50000

# shut down sender
shutdown_when_empty 2
wait_shutdown 2
# now it is time to stop the receiver as well
shutdown_when_empty
wait_shutdown

# do the final check
seq_check 1 50000

exit_test
