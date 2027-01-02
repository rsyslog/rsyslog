#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# Verify that imklog works with the largest accepted maxMessageSize.
# imklog sizes its receive buffer from maxMessageSize plus one byte for
# the terminating NUL. With maxMessageSize=2147483647 that size must be
# computed without signed int overflow; sanitizer builds abort on it.
# LogPath points to a regular file with one line.
# Oracle: the line arrives unchanged and rsyslogd shuts down cleanly.
# Without sanitizers this test also passes on unfixed code; it is a
# regression check for the sanitizer builds.
# Where the 2 GiB buffer cannot be allocated (always on 32-bit), imklog must
# fall back to its smaller buffer and still deliver the line.
# Shut down by signal, not via imdiag: an imdiag connection needs a session
# buffer of maxMessageSize bytes as well. This loses nothing, because the
# only record is already in the output file when shutdown starts.
. ${srcdir:=.}/diag.sh init
# Solaris uses imsolaris. An imklog module file can exist without a kernel input driver.
skip_platform "SunOS" "imklog is not supported on Solaris"
require_plugin imklog
printf 'msgnum:1\n' > "$RSYSLOG_DYNNAME.kmsg"
generate_conf
add_conf '
global(maxMessageSize="2147483647")
module(load="../plugins/imklog/.libs/imklog" logpath="'$RSYSLOG_DYNNAME.kmsg'")

template(name="outfmt" type="string" string="%msg%\n")
:msg, contains, "msgnum:" action(type="omfile" template="outfmt" file="'$RSYSLOG_OUT_LOG'")
'
startup
wait_file_lines "$RSYSLOG_OUT_LOG" 1
shutdown_immediate
wait_shutdown
export EXPECTED="msgnum:1"
cmp_exact
exit_test
