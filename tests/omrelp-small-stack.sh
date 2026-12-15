#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# Regression test for https://github.com/rsyslog/rsyslog/issues/7667
# Action queue worker threads must get rsyslog's own thread stack size,
# not the libc default. On musl (Alpine) that default is 128 KiB, and the
# omrelp send path with debug output enabled overflowed it, crashing the
# sender right after the RELP "open" frame.
# The sender runs with debug logging on and the override_thread_stack.c
# preload, which gives every pthread_attr_init() object a 128 KiB stack
# size, as musl does; the main thread keeps its normal stack. This
# recreates the Alpine condition on a glibc host.
# Oracle: all messages arrive at the receiver (seq_check); without the
# fix the sender segfaults and the sequence is incomplete.
# Skipped under ASan: the preload would load before the ASan runtime.
# This file is part of the rsyslog project, released under ASL 2.0
. ${srcdir:=.}/diag.sh init
skip_ASAN "LD_PRELOAD conflicts with ASan runtime load order"
export NUMMESSAGES=100
########## receiver ##########
generate_conf
add_conf '
module(load="../plugins/imrelp/.libs/imrelp")
input(type="imrelp" address="127.0.0.1" port="0")

$template outfmt,"%msg:F,58:2%\n"
:msg, contains, "msgnum:" action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
'
startup
assign_single_tcp_listener_port PORT_RCVR

########## sender: small default thread stack, debug output on ##########
generate_conf 2
add_conf '
module(load="../plugins/omrelp/.libs/omrelp")

action(type="omrelp" name="omrelp" target="127.0.0.1" port="'$PORT_RCVR'"
       queue.type="LinkedList")
' 2
export RSYSLOG_PRELOAD=.libs/liboverride_thread_stack.so
export RSYSLOG_DEBUG="debug nostdout"
export RSYSLOG_DEBUGLOG="$RSYSLOG_DYNNAME.sender.debuglog"
startup 2
unset RSYSLOG_PRELOAD RSYSLOG_DEBUG RSYSLOG_DEBUGLOG

injectmsg2 0 $NUMMESSAGES

shutdown_when_empty 2
wait_shutdown 2
shutdown_when_empty
wait_shutdown

seq_check
exit_test
