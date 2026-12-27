#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Intent: with debug output on, the stream read debug print must print
# only the bytes read. strmReadBuf() printed the unterminated read buffer
# with "%*s" (a field width, not a precision), so printf read past the
# end of the heap buffer until it met a NUL byte.
# Setup: debug output goes to a file (RSYSLOG_DEBUG/RSYSLOG_DEBUGLOG);
# imfile reads 20 lines of 1000 'a' bytes, so every read fills the whole
# I/O buffer with non-NUL bytes.
# Oracle: all 20 lines arrive and rsyslogd shuts down cleanly. Under ASan
# the old print aborts rsyslogd with a heap-buffer-overflow report on the
# first full read, so the lines never arrive. Without ASan the over-read
# usually goes unnoticed; the test is meant for the sanitizer CI lanes.
. ${srcdir:=.}/diag.sh init
export NUMMESSAGES=20
export RSYSLOG_DEBUG="debug nostdout"
export RSYSLOG_DEBUGLOG="$RSYSLOG_DYNNAME.debuglog"
generate_conf
add_conf '
global(maxMessageSize="4k")
module(load="../plugins/imfile/.libs/imfile")
input(type="imfile" File="./'$RSYSLOG_DYNNAME'.input" tag="file:")
template(name="outfmt" type="string" string="%msg:1:5%\n")
if $syslogtag == "file:" then
	action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="outfmt")
'
line=$(printf 'a%.0s' $(seq 1 1000))
for i in $(seq 1 $NUMMESSAGES); do echo "$line"; done > "$RSYSLOG_DYNNAME.input"
startup
wait_file_lines "$RSYSLOG_OUT_LOG" $NUMMESSAGES
shutdown_when_empty
wait_shutdown
unset RSYSLOG_DEBUG RSYSLOG_DEBUGLOG
export EXPECTED=$(for i in $(seq 1 $NUMMESSAGES); do echo aaaaa; done)
cmp_exact
exit_test
