#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Developed by Adiscon GmbH for the rsyslog testbench.
# Licensed under the Apache License, Version 2.0. See COPYING.ASL20.
#
# Test for the getenv() RainerScript function (added 2009-11-03 by Rgerhards).
# A filter compares each message with getenv("MSGNUM"); all 10000 injected
# messages must match and be written, so the complete 0..9999 sequence in
# the output file is the oracle. Unset variables are not covered. The queue
# is drained by wait_file_lines, so there is no timing dependence.
# uncomment for debugging support:
export NUMMESSAGES=10000
export QUEUE_EMPTY_CHECK_FUNC=wait_file_lines
export MSGNUM="msgnum:"
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
$template outfmt,"%msg:F,58:2%\n"
template(name="dynfile" type="string" string=`echo $RSYSLOG_OUT_LOG`) # trick to use relative path names!
if $msg contains getenv("MSGNUM") then ?dynfile;outfmt
'
startup
injectmsg
shutdown_when_empty
wait_shutdown
seq_check
exit_test
