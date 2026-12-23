#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Rainer Gerhards and Adiscon GmbH.
# Verify that a TCP connection is refused when its receive buffer cannot be
# allocated. The buffer has maxMessageSize + 1 bytes, so with the largest
# accepted maxMessageSize and an address space limit below 2 GiB the
# allocation always fails.
# Oracle: rsyslogd logs that it could not process the incoming connection,
# stays alive after the sender has written data, and shuts down cleanly.
# Shut down by signal: an imdiag connection would be refused as well.
. ${srcdir:=.}/diag.sh init
if [ "$(uname)" != "Linux" ]; then
	echo "test relies on ulimit -v as implemented on Linux"
	skip_test
fi
skip_ASAN "an address space limit prevents ASan from reserving its shadow memory"
skip_TSAN "an address space limit prevents TSan from reserving its shadow memory"
require_plugin imtcp
generate_conf
add_conf '
global(maxMessageSize="2147483647")
module(load="../plugins/imtcp/.libs/imtcp")
input(type="imtcp" address="127.0.0.1" port="0" listenPortFileName="'$RSYSLOG_DYNNAME'.tcpflood_port")
'
ulimit -v 2000000 || skip_test
startup
assign_tcpflood_port "$RSYSLOG_DYNNAME.tcpflood_port"
# The peer may reset the connection at any time, so ignore write errors.
( printf '<13>msgnum:1\n' > "/dev/tcp/127.0.0.1/$TCPFLOOD_PORT" ) 2>/dev/null || true
wait_content "failed to process incoming connection" "$RSYSLOG_DYNNAME.started"
shutdown_immediate
wait_shutdown
exit_test
