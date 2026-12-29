#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
## @brief ompipe must handle a pipe descriptor above FD_SETSIZE (1024).
##
## Intent: ompipe kept the pipe descriptor in a short and checked write
## readiness in tryResume() with select()/FD_SET, which writes outside the
## fd_set for descriptors >= 1024. A preload helper
## (liboverride_open_highfd) moves the FIFO descriptor to >= 2000; the soft
## fd limit is raised so that is possible.
## Stimulus: rsyslog writes into a FIFO nobody else reads; after 64 KiB the
## write fails with EAGAIN, the action is suspended and tryResume() runs.
## Oracle: rsyslogd keeps running (pid alive, clean shutdown) after several
## resume attempts. Before the fix FD_SET on fd 2000 aborts the process
## (_FORTIFY_SOURCE "buffer overflow detected") or corrupts the stack.
. ${srcdir:=.}/diag.sh init
skip_ASAN "LD_PRELOAD helper"
ulimit -n 4096 2>/dev/null || skip_test "cannot raise the soft fd limit to 4096"
FIFO="$RSYSLOG_DYNNAME.highfd-fifo"
mkfifo "$FIFO"
export RSYSLOG_PRELOAD=.libs/liboverride_open_highfd.so
generate_conf
add_conf '
template(name="big" type="string" string="%msg% '$(printf 'p%.0s' $(seq 1 300))'\n")
if $msg contains "msgnum:" then
	action(type="ompipe" pipe="'$PWD/$FIFO'" template="big"
	       action.resumeInterval="1" action.resumeRetryCount="-1"
	       queue.type="LinkedList" queue.timeoutShutdown="100"
	       queue.timeoutActionCompletion="100")
'
startup
injectmsg 0 1000
# several resume cycles (resumeInterval 1 s, backoff grows slowly at first)
sleep 6
if ! kill -0 "$(cat "$RSYSLOG_PIDBASE.pid")" 2>/dev/null; then
	echo "FAIL: rsyslogd died while resuming the ompipe action on a high fd"
	cat "$RSYSLOG_DYNNAME.started" 2>/dev/null
	error_exit 1
fi
shutdown_immediate
wait_shutdown
rm -f "$FIFO"
exit_test
