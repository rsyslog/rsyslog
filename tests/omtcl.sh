#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# The original uppercase transformation and every numbered message must
# survive evaluation by a shared action with multiple queue workers.
. ${srcdir:=.}/diag.sh init
generate_conf
add_conf '
$ModLoad ../contrib/omtcl/.libs/omtcl
$ActionQueueType LinkedList
$ActionQueueWorkerThreads 3
$ActionQueueWorkerThreadMinimumMessages 1
$template tcldict, "message \"%msg:::json%\" fromhost \"%HOSTNAME:::json%\" facility \"%syslogfacility-text%\" priority \"%syslogpriority-text%\" timereported \"%timereported:::date-rfc3339%\" timegenerated \"%timegenerated:::date-rfc3339%\" raw \"%rawmsg:::json%\" tag \"%syslogtag:::json%\""
'
add_conf "*.* :omtcl:$srcdir/omtcl.tcl,doAction;tcldict
"
startup
echo 'injectmsg literal <167>Mar  1 01:00:00 192.0.2.8 tag hello world' | \
	./diagtalker -p$IMDIAG_PORT || error_exit $?
injectmsg 0 100
echo doing shutdown
shutdown_when_empty
echo wait on shutdown
wait_shutdown
content_check 'HELLO WORLD'
content_check_with_count "uppercase message: << MSGNUM:" 100
exit_test
