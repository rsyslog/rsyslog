#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Behaviour guard (not the ANT-2026-Z3ZZ1GDO regression test, which is
# imuxsock-annotate-z.sh): a local text record starting with "z" must survive
# regular parser dispatch unchanged even when legacy compression support is
# enabled, now that imuxsock marks every message NO_LEGACY_Z_DECOMPRESS.
# This test passes on older versions as well (decompressing plain text fails
# and the message was kept). Oracle: the exact raw payload is logged.
. "${srcdir:=.}/diag.sh" init
export NUMMESSAGES=1
export QUEUE_EMPTY_CHECK_FUNC=wait_file_lines
generate_conf
add_conf '
global(parser.supportCompressionExtension="on")
module(load="../plugins/imuxsock/.libs/imuxsock" sysSock.use="off")
input(type="imuxsock" socket="'$RSYSLOG_DYNNAME'.sock" useSpecialParser="off")
template(name="out" type="string" string="%rawmsg%\n")
if $inputname == "imuxsock" then action(type="omfile" file="'$RSYSLOG_OUT_LOG'" template="out")
'
startup
./syslog_caller -m1 -u "$RSYSLOG_DYNNAME.sock" -R 'zero count'
shutdown_when_empty
wait_shutdown
export EXPECTED='zero count'
cmp_exact
exit_test
