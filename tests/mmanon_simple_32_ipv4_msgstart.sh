#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# Simple IPv4 anonymization with ipv4.bits=32 rewrites all four octets. The
# walk over the octets runs backwards from the end of the address. When the
# address is the very first thing in the message text (no blank after the
# tag), it must stop at the first byte of the message copy and never read or
# write the byte before it.
# Oracle: the exact output below, and on sanitizer builds (ASan/valgrind CI
# lanes) the absence of a heap-buffer-overflow report; before the fix the
# walk read one byte before the buffer for every such message. On a regular
# glibc build that byte is not a digit, so the output alone does not show
# the defect.
# YAML companion: yaml-mmanon-simple-32-msgstart.sh.
# This file is part of the rsyslog project, released under ASL 2.0
. ${srcdir:=.}/diag.sh init
require_plugin imtcp
require_plugin mmanon
generate_conf
add_conf '
template(name="outfmt" type="string" string="%msg%\n")

module(load="../plugins/mmanon/.libs/mmanon")
module(load="../plugins/imtcp/.libs/imtcp")
input(type="imtcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port" ruleset="testing")

ruleset(name="testing") {
	action(type="mmanon" ipv4.bits="32" ipv4.mode="simple" ipv4.replacechar="*")
	action(type="omfile" file=`echo $RSYSLOG_OUT_LOG` template="outfmt")
}'

startup
tcpflood -m1 -M "\"<129>Mar 10 01:00:00 172.20.245.8 tag:1.2.3.4
<129>Mar 10 01:00:00 172.20.245.8 tag:172.0.234.255 after
<129>Mar 10 01:00:00 172.20.245.8 tag:9.8.7.6\""

shutdown_when_empty
wait_shutdown
export EXPECTED='*.*.*.*
***.*.***.*** after
*.*.*.*'
cmp_exact

exit_test
